#include "Updater.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QVersionNumber>
#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/private/qzipreader_p.h>

#ifndef FORMA_UPDATE_URL
#define FORMA_UPDATE_URL ""
#endif

namespace forma {

namespace update {

std::optional<ReleasePackage> parseChecksums(const QByteArray& text) {
    // sha256sum format: "<64 hex>  <name>" (or " *<name>" for binary mode)
    static const QRegularExpression line(
        QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(FORMA-(\\d+\\.\\d+\\.\\d+)-win64-portable\\.zip)$"));
    std::optional<ReleasePackage> best;
    for (const QByteArray& raw : text.split('\n')) {
        const QRegularExpressionMatch m = line.match(QString::fromLatin1(raw).trimmed());
        if (!m.hasMatch()) continue;
        ReleasePackage p{m.captured(3), m.captured(2), m.captured(1).toLatin1().toLower()};
        if (!best || isNewer(p.version, best->version)) best = p;
    }
    return best;
}

bool isNewer(const QString& candidate, const QString& current) {
    const QVersionNumber a = QVersionNumber::fromString(candidate), b = QVersionNumber::fromString(current);
    return !a.isNull() && !b.isNull() && a > b;
}

QByteArray sha256File(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return {};
    return h.result().toHex();
}

QString extractZip(const QString& zipPath, const QString& destDir, const std::function<void(double)>& progress,
                   const std::atomic_bool* cancel) {
    QZipReader zip(zipPath);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError)
        return QCoreApplication::translate("Updater", "The download is not a readable ZIP archive.");
    const QList<QZipReader::FileInfo> entries = zip.fileInfoList();
    if (entries.isEmpty()) return QCoreApplication::translate("Updater", "The downloaded archive is empty.");
    qint64 total = 0;
    for (const auto& e : entries) total += std::max<qint64>(0, e.size);
    const QDir dest(destDir);
    if (!QDir().mkpath(destDir)) return QCoreApplication::translate("Updater", "Could not create %1.").arg(QDir::toNativeSeparators(destDir));
    qint64 done = 0;
    for (const auto& e : entries) {
        if (cancel && cancel->load()) return QStringLiteral("cancelled");
        QString rel = e.filePath;
        rel.replace(QLatin1Char('\\'), QLatin1Char('/'));
        const QStringList parts = rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (rel.isEmpty() || rel.startsWith(QLatin1Char('/')) || rel.contains(QLatin1Char(':')) || parts.contains(QStringLiteral("..")) || e.isSymLink)
            return QCoreApplication::translate("Updater", "The archive contains an entry that cannot be unpacked safely: %1").arg(e.filePath);
        const QString out = dest.filePath(parts.join(QLatin1Char('/')));
        if (e.isDir) {
            if (!QDir().mkpath(out)) return QCoreApplication::translate("Updater", "Could not create %1.").arg(QDir::toNativeSeparators(out));
            continue;
        }
        if (!QDir().mkpath(QFileInfo(out).path())) return QCoreApplication::translate("Updater", "Could not create %1.").arg(QDir::toNativeSeparators(QFileInfo(out).path()));
        // QZipReader lists names with '/', but finds an entry's data only under its stored name, which
        // Windows PowerShell 5.1's Compress-Archive writes with '\'.
        QByteArray data = zip.fileData(e.filePath);
        if (data.isEmpty() && e.size > 0) data = zip.fileData(QString(e.filePath).replace(QLatin1Char('/'), QLatin1Char('\\')));
        if (data.size() != e.size) return QCoreApplication::translate("Updater", "The archive is damaged (%1).").arg(e.filePath);
        QFile f(out);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size())
            return QCoreApplication::translate("Updater", "Could not write %1.").arg(QDir::toNativeSeparators(out));
        done += e.size;
        if (progress && total > 0) progress(double(done) / double(total));
    }
    return {};
}

QUrl defaultFeed() {
    const QString test = qEnvironmentVariable("FORMA_UPDATE_FEED");
    if (!test.isEmpty()) {
        const QUrl u(test);
        const QString h = u.host();
        if (u.scheme() == QLatin1String("http") && (h == QLatin1String("127.0.0.1") || h == QLatin1String("localhost") || h == QLatin1String("::1")))
            return u;
        qWarning("FORMA: FORMA_UPDATE_FEED ignored: only an http address on this computer is accepted");
    }
    return QUrl(QStringLiteral(FORMA_UPDATE_URL));
}

} // namespace update

using namespace update;

namespace {
constexpr qint64 kMaxPackageBytes = qint64(1) << 30;   // refuse anything larger than 1 GiB
const char* kUserAgent = "FORMA";
// "the server answered 404 Not Found" for HTTP errors, Qt's description for network errors
QString replyProblem(QNetworkReply* r) {
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 300) {
        const QString reason = r->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        return QCoreApplication::translate("Updater", "the server answered %1 %2").arg(status).arg(reason).trimmed();
    }
    return r->errorString();
}
}

Updater::Updater(QObject* parent) : Updater(Options{}, parent) {}

Updater::Updater(const Options& o, QObject* parent) : QObject(parent) {
    m_current = o.currentVersion.isEmpty() ? QStringLiteral(FORMA_VERSION) : o.currentVersion;
    m_feed = o.feed.isEmpty() ? defaultFeed() : o.feed;
    m_stagingRoot = o.stagingRoot.isEmpty()
        ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("updates"))
        : o.stagingRoot;
    m_appDir = o.appDir.isEmpty() ? QCoreApplication::applicationDirPath() : o.appDir;
}

Updater::~Updater() {
    if (m_cancelPrep) m_cancelPrep->store(true);
    if (m_reply) m_reply->abort();
}

QNetworkAccessManager* Updater::nam() {
    if (!m_nam) {
        QNetworkProxyFactory::setUseSystemConfiguration(true);   // honour the Windows proxy settings
        m_nam = new QNetworkAccessManager(this);
    }
    return m_nam;
}

QUrl Updater::feedUrl(const QString& path) const { return QUrl(m_feed.toString(QUrl::StripTrailingSlash) + path); }

bool Updater::autoCheck() const { return QSettings().value(QStringLiteral("updates/autoCheck"), true).toBool(); }

void Updater::setAutoCheck(bool on) {
    if (on == autoCheck()) return;
    QSettings().setValue(QStringLiteral("updates/autoCheck"), on);
    emit autoCheckChanged();
}

QString Updater::releaseUrl() const {
    const QString v = m_package ? m_package->version : m_latest;
    return v.isEmpty() ? releasesUrl() : feedUrl(QStringLiteral("/tag/v") + v).toString();
}

QString Updater::lastChecked() const { return QSettings().value(QStringLiteral("updates/lastCheck")).toString(); }

double Updater::progress() const {
    if (m_state == QLatin1String("downloading")) return m_total > 0 ? double(m_received) / double(m_total) : 0.0;
    if (m_state == QLatin1String("preparing")) return m_prepProgress;
    if (m_state == QLatin1String("ready") || m_state == QLatin1String("installing")) return 1.0;
    return 0.0;
}

QString Updater::progressText() const {
    const QString v = m_package ? m_package->version : m_latest;
    if (m_state == QLatin1String("downloading")) {
        if (m_total <= 0) return tr("Downloading FORMA %1\u2026").arg(v);
        return tr("Downloading FORMA %1\u2026 %2 of %3 MB").arg(v)
            .arg(double(m_received) / 1048576.0, 0, 'f', 1).arg(double(m_total) / 1048576.0, 0, 'f', 1);
    }
    if (m_state == QLatin1String("preparing")) return tr("Checking and unpacking FORMA %1\u2026").arg(v);
    if (m_state == QLatin1String("ready")) return tr("FORMA %1 is ready to install.").arg(v);
    if (m_state == QLatin1String("installing")) return tr("Restarting into FORMA %1\u2026").arg(v);
    return {};
}

void Updater::setState(const QString& s, const QString& message) {
    m_state = s;
    m_message = message;
    emit stateChanged();
    emit progressChanged();
}

void Updater::fail(const QString& message) {
    qWarning("FORMA: update: %s", qPrintable(message));
    setState(QStringLiteral("error"), message);
}

// ------------------------------------------------------------------ check
void Updater::check(bool userInitiated) {
    if (!configured()) return;
    if (m_state == QLatin1String("checking")) { m_userCheck = m_userCheck || userInitiated; return; }
    if (m_reply || m_state == QLatin1String("downloading") || m_state == QLatin1String("preparing")
        || m_state == QLatin1String("ready") || m_state == QLatin1String("installing"))
        return;
    m_userCheck = userInitiated;
    const QUrl url = feedUrl(QStringLiteral("/latest/download/SHA256SUMS.txt"));
    qInfo("FORMA: checking for updates (%s)", qPrintable(url.toString()));
    setState(QStringLiteral("checking"));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kUserAgent));
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setTransferTimeout(20000);
    m_reply = nam()->get(req);
    connect(m_reply, &QNetworkReply::finished, this, &Updater::onCheckFinished);
}

void Updater::onCheckFinished() {
    QNetworkReply* r = m_reply;
    m_reply = nullptr;
    if (!r) return;
    r->deleteLater();
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool user = m_userCheck;
    m_userCheck = false;
    auto quietOrFail = [&](const QString& why) {
        if (user) fail(why);
        else {
            qWarning("FORMA: update check: %s", qPrintable(why));
            setState(m_package ? QStringLiteral("available") : QStringLiteral("idle"));
        }
    };
    if (r->error() != QNetworkReply::NoError || status != 200) {
        quietOrFail(tr("Could not check for updates: %1").arg(replyProblem(r)));
        return;
    }
    QSettings().setValue(QStringLiteral("updates/lastCheck"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    const std::optional<ReleasePackage> pkg = parseChecksums(r->read(64 * 1024));
    if (!pkg) {
        quietOrFail(tr("The newest release does not list a Windows package."));
        return;
    }
    m_latest = pkg->version;
    if (isNewer(pkg->version, m_current)) {
        const bool fresh = !m_package || m_package->version != pkg->version;
        m_package = pkg;
        if (fresh) qInfo("FORMA: FORMA %s is available (this is %s)", qPrintable(pkg->version), qPrintable(m_current));
        setState(QStringLiteral("available"));
    } else {
        m_package.reset();
        qInfo("FORMA: up to date (newest release %s)", qPrintable(pkg->version));
        setState(QStringLiteral("upToDate"));
    }
}

// ------------------------------------------------------------------ download, verify, unpack
QString Updater::installProblem() const {
#ifndef Q_OS_WIN
    return tr("FORMA updates itself on Windows only.");
#else
    const QString v = m_package ? m_package->version : m_latest;
    const QDir app(m_appDir);
    if (!QFile::exists(app.filePath(QLatin1String(kManifestName))))
        return tr("This copy of FORMA was not installed from a release package, so it cannot replace itself. "
                  "Download FORMA %1 from the releases page.").arg(v);
    // The program folder is replaced by renaming it, which needs write access to the folder that contains it.
    QDir parent(m_appDir);
    if (!parent.cdUp()) return tr("FORMA cannot update a program folder at the root of a drive.");
    const QString probe = parent.filePath(app.dirName() + QStringLiteral(".update-probe"));
    QDir().rmdir(probe);
    if (!QDir().mkdir(probe))
        return tr("Windows does not allow FORMA to change %1, so it cannot replace itself there. "
                  "Download FORMA %2 from the releases page.").arg(QDir::toNativeSeparators(parent.path()), v);
    QDir().rmdir(probe);
    return {};
#endif
}

void Updater::download() {
    if (!m_package || m_reply) return;
    if (m_state != QLatin1String("available") && m_state != QLatin1String("error") && m_state != QLatin1String("upToDate")
        && m_state != QLatin1String("idle"))
        return;
    const QString problem = installProblem();
    if (!problem.isEmpty()) { fail(problem); return; }

    m_stageDir = QDir(m_stagingRoot).filePath(m_package->version);
    QDir(m_stageDir).removeRecursively();
    if (!QDir().mkpath(m_stageDir)) { fail(tr("Could not create %1.").arg(QDir::toNativeSeparators(m_stageDir))); return; }
    m_file = std::make_unique<QFile>(QDir(m_stageDir).filePath(m_package->fileName + QStringLiteral(".part")));
    if (!m_file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(tr("Could not write to %1.").arg(QDir::toNativeSeparators(m_stageDir)));
        m_file.reset();
        return;
    }
    m_received = m_total = 0;
    m_prepProgress = 0.0;
    m_stagedExe.clear();
    const QUrl url = feedUrl(QStringLiteral("/download/v%1/%2").arg(m_package->version, m_package->fileName));
    qInfo("FORMA: downloading %s", qPrintable(url.toString()));
    setState(QStringLiteral("downloading"));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kUserAgent));
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setTransferTimeout(60000);   // abort if no data arrives for a minute
    m_reply = nam()->get(req);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (!m_reply || !m_file) return;
        const QByteArray chunk = m_reply->readAll();
        if (m_file->write(chunk) != chunk.size()) {
            m_message = tr("Could not write the download to %1.").arg(QDir::toNativeSeparators(m_stageDir));
            m_reply->abort();
        }
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        m_received = received;
        m_total = total;
        if (std::max(received, total) > kMaxPackageBytes && m_reply) {
            m_message = tr("The download is larger than expected and was stopped.");
            m_reply->abort();
        }
        emit progressChanged();
    });
    connect(m_reply, &QNetworkReply::finished, this, &Updater::onDownloadFinished);
}

void Updater::onDownloadFinished() {
    QNetworkReply* r = m_reply;
    m_reply = nullptr;
    if (!r) return;
    r->deleteLater();
    if (m_state != QLatin1String("downloading")) return;   // cancelled
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (r->error() == QNetworkReply::NoError && m_file) m_file->write(r->readAll());
    if (r->error() != QNetworkReply::NoError || status != 200 || !m_file) {
        const QString why = !m_message.isEmpty() ? m_message : replyProblem(r);
        clearDownload(true);
        fail(tr("The download of FORMA %1 failed: %2").arg(m_package ? m_package->version : QString(), why));
        return;
    }
    m_file->close();
    const QString part = m_file->fileName();
    m_file.reset();
    const QString zip = part.chopped(5);   // drop ".part"
    QFile::remove(zip);
    if (!QFile::rename(part, zip)) { clearDownload(true); fail(tr("Could not store the download.")); return; }
    prepare();
}

void Updater::prepare() {
    setState(QStringLiteral("preparing"));
    m_cancelPrep = std::make_shared<std::atomic_bool>(false);
    const QString zip = QDir(m_stageDir).filePath(m_package->fileName);
    const QString appDir = QDir(m_stageDir).filePath(QStringLiteral("app"));
    const QByteArray expected = m_package->sha256;
    const auto cancel = m_cancelPrep;
    QPointer<Updater> self(this);
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, zip, appDir, cancel] {
        const QString err = watcher->result();
        watcher->deleteLater();
        if (cancel->load() || m_state != QLatin1String("preparing")) return;
        QFile::remove(zip);
        if (!err.isEmpty()) { clearDownload(true); fail(err); return; }
        // the package holds one folder (FORMA-<version>-win64) with FORMA.exe and the file list
        QString exe;
        const QDir root(appDir);
        if (QFile::exists(root.filePath(QStringLiteral("FORMA.exe")))) exe = root.filePath(QStringLiteral("FORMA.exe"));
        for (const QString& d : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (exe.isEmpty() && QFile::exists(root.filePath(d + QStringLiteral("/FORMA.exe")))) exe = root.filePath(d + QStringLiteral("/FORMA.exe"));
        if (exe.isEmpty() || !QFile::exists(QFileInfo(exe).dir().filePath(QLatin1String(kManifestName)))) {
            clearDownload(true);
            fail(tr("The downloaded package does not contain FORMA.exe and its file list."));
            return;
        }
        m_stagedExe = exe;
        qInfo("FORMA: FORMA %s is downloaded, verified and unpacked", qPrintable(m_package->version));
        setState(QStringLiteral("ready"));
        emit readyToInstall();
    });
    watcher->setFuture(QtConcurrent::run([zip, appDir, expected, cancel, self]() -> QString {
        const QByteArray actual = sha256File(zip);
        if (actual != expected)
            return QCoreApplication::translate("Updater", "The download is damaged: its checksum does not match the release. Try again.");
        double last = 0.0;
        return extractZip(zip, appDir, [&](double p) {
            if (p - last < 0.01 && p < 1.0) return;
            last = p;
            if (QObject* ctx = self.data())
                QMetaObject::invokeMethod(ctx, [self, p] {
                    if (self && self->m_state == QLatin1String("preparing")) { self->m_prepProgress = p; emit self->progressChanged(); }
                }, Qt::QueuedConnection);
        }, cancel.get());
    }));
}

void Updater::clearDownload(bool removeFiles) {
    if (m_cancelPrep) m_cancelPrep->store(true);
    m_cancelPrep.reset();
    if (m_file) { m_file->close(); m_file.reset(); }
    m_received = m_total = 0;
    m_prepProgress = 0.0;
    m_stagedExe.clear();
    if (removeFiles && !m_stageDir.isEmpty()) QDir(m_stageDir).removeRecursively();
}

void Updater::cancel() {
    if (m_state == QLatin1String("downloading") || m_state == QLatin1String("preparing") || m_state == QLatin1String("ready")) {
        qInfo("FORMA: update cancelled");
        setState(m_package ? QStringLiteral("available") : QStringLiteral("idle"));
        if (m_reply) m_reply->abort();
        clearDownload(true);
    } else if (m_state == QLatin1String("checking")) {
        if (m_reply) { QNetworkReply* r = m_reply; m_reply = nullptr; r->abort(); r->deleteLater(); }
        setState(m_package ? QStringLiteral("available") : QStringLiteral("idle"));
    }
}

bool Updater::installAndRestart(const QString& reopenFile) {
    if (m_state != QLatin1String("ready") || m_stagedExe.isEmpty() || !m_package) return false;
    QStringList args{QStringLiteral("--apply-update"), QDir::toNativeSeparators(m_appDir),
                     QStringLiteral("--wait-pid"), QString::number(QCoreApplication::applicationPid()),
                     QStringLiteral("--from-version"), m_current, QStringLiteral("--to-version"), m_package->version};
    if (!reopenFile.isEmpty() && QFileInfo(reopenFile).isFile()) args << QStringLiteral("--open") << QDir::toNativeSeparators(reopenFile);
    qint64 pid = 0;
    if (!QProcess::startDetached(m_stagedExe, args, QFileInfo(m_stagedExe).path(), &pid)) {
        fail(tr("Could not start the installer of FORMA %1.").arg(m_package->version));
        return false;
    }
    qInfo("FORMA: installer of FORMA %s started (process %lld); closing for the update", qPrintable(m_package->version), pid);
    setState(QStringLiteral("installing"));
    return true;
}

// ------------------------------------------------------------------ automatic checks and housekeeping
void Updater::startAutomaticChecks() {
    if (!configured() || m_timer) return;
    m_timer = new QTimer(this);
    m_timer->setInterval(12 * 60 * 60 * 1000);
    connect(m_timer, &QTimer::timeout, this, [this] { if (autoCheck() && !m_package) check(false); });
    m_timer->start();
    QTimer::singleShot(8000, this, [this] { if (autoCheck()) check(false); });
}

void Updater::startupMaintenance() {
    QSettings s;
    // An installer that just put this version in place waits for this before it removes the old one.
    s.setValue(QStringLiteral("updates/startedPid"), QCoreApplication::applicationPid());
    const QString from = s.value(QStringLiteral("updates/justUpdatedFrom")).toString();
    if (!from.isEmpty()) {
        s.remove(QStringLiteral("updates/justUpdatedFrom"));
        qInfo("FORMA: updated from %s to %s", qPrintable(from), qPrintable(m_current));
        emit notify(tr("FORMA was updated from %1 to %2.").arg(from, m_current), QStringLiteral("info"));
    }
    s.sync();
    // Right after an update its installer is still running from the unpacked download (it removes
    // the previous program folder once this window is up), so leftovers are removed later.
    if (from.isEmpty()) removeLeftovers();
    QTimer::singleShot(3 * 60 * 1000, this, &Updater::removeLeftovers);
}

void Updater::removeLeftovers() {
    QSettings s;
    QStringList keep;
    for (const QString& dir : s.value(QStringLiteral("updates/cleanup")).toStringList()) {
        const QFileInfo fi(dir);
        const bool ours = fi.fileName().endsWith(QLatin1String(".old-update")) || fi.fileName().endsWith(QLatin1String(".failed-update"));
        if (!fi.exists() || !ours) continue;
        if (!QDir(dir).removeRecursively()) keep << dir;
    }
    if (keep.isEmpty()) s.remove(QStringLiteral("updates/cleanup"));
    else s.setValue(QStringLiteral("updates/cleanup"), keep);
    const QDir root(m_stagingRoot);
    for (const QString& d : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString path = root.filePath(d);
        if (!m_stageDir.isEmpty() && QDir::cleanPath(path) == QDir::cleanPath(m_stageDir)) continue;   // in use
        QDir(path).removeRecursively();
    }
}

} // namespace forma
