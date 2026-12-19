// Update check, download and self-install. A small HTTP server on 127.0.0.1 plays the GitHub
// releases page; nothing leaves the computer.
#include "UpdateInstall.h"
#include "Updater.h"
#include <QBuffer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtCore/private/qzipwriter_p.h>
#include <QtTest>

using namespace forma;
using namespace forma::update;

namespace {

// HTTP/1.1, one request per connection: path -> status, body, optional redirect
class FeedServer : public QObject {
public:
    struct Route { int status = 200; QByteArray body; QByteArray location; };
    QHash<QString, Route> routes;
    QStringList requests;

    FeedServer() {
        QVERIFY(m_server.listen(QHostAddress::LocalHost));
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* s = m_server.nextPendingConnection()) serve(s);
        });
    }
    QString base() const { return QStringLiteral("http://127.0.0.1:%1/forma/releases").arg(m_server.serverPort()); }

private:
    void serve(QTcpSocket* s) {
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, s, [this, s] {
            QByteArray buf = s->property("buf").toByteArray() + s->readAll();
            s->setProperty("buf", buf);
            if (!buf.contains("\r\n\r\n")) return;
            const QList<QByteArray> first = buf.left(buf.indexOf("\r\n")).split(' ');
            const QString path = first.size() > 1 ? QString::fromLatin1(first[1]) : QString();
            requests << path;
            const Route r = routes.value(path, Route{404, "not found", {}});
            const char* reason = r.status == 200 ? "OK" : r.status == 302 ? "Found" : "Not Found";
            QByteArray resp = "HTTP/1.1 " + QByteArray::number(r.status) + ' ' + reason + "\r\nContent-Length: "
                + QByteArray::number(r.body.size()) + "\r\nContent-Type: application/octet-stream\r\nConnection: close\r\n";
            if (!r.location.isEmpty()) resp += "Location: " + r.location + "\r\n";
            resp += "\r\n" + r.body;
            s->write(resp);
            s->disconnectFromHost();
        });
    }
    QTcpServer m_server;
};

QByteArray zipOf(const QList<QPair<QString, QByteArray>>& files) {
    QBuffer buf;
    buf.open(QIODevice::WriteOnly);
    QZipWriter w(&buf);
    for (const auto& [name, data] : files) w.addFile(name, data);
    w.close();
    return buf.data();
}

// a release package like tools/package.ps1 makes: one folder with FORMA.exe and its file list
QByteArray packageZip(const QString& version) {
    const QString top = QStringLiteral("FORMA-%1-win64/").arg(version);
    return zipOf({{top + QStringLiteral("FORMA.exe"), "new exe " + version.toLatin1()},
                  {top + QStringLiteral("Qt6Core.dll"), "new core"},
                  {top + QStringLiteral("platforms/qwindows.dll"), "new plugin"},
                  {top + QStringLiteral("forma-files.txt"), "FORMA.exe\nQt6Core.dll\nplatforms/qwindows.dll\nforma-files.txt\n"}});
}

QByteArray sums(const QString& version, const QByteArray& zip) {
    return QCryptographicHash::hash(zip, QCryptographicHash::Sha256).toHex() + "  FORMA-" + version.toLatin1() + "-win64-portable.zip\n"
         + QByteArray(64, 'a') + "  FORMA-" + version.toLatin1() + "-win64-setup.exe\n";
}

void writeFile(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
    f.write(data);
}

QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class TestUpdate : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(QStringLiteral("FORMA-tests"));   // keep FORMA's own settings untouched
        QCoreApplication::setApplicationName(QStringLiteral("tst_update"));
        QSettings().clear();
    }
    void cleanupTestCase() { QSettings().clear(); }

    void parsesChecksums() {
        const QByteArray text =
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  FORMA-1.2.0-win64-portable.zip\r\n"
            "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA *FORMA-1.10.0-win64-portable.zip\r\n"
            "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb  FORMA-1.10.0-win64-setup.exe\r\n"
            "not a checksum line\n";
        const auto p = parseChecksums(text);
        QVERIFY(p.has_value());
        QCOMPARE(p->version, QStringLiteral("1.10.0"));   // numeric comparison, not text
        QCOMPARE(p->fileName, QStringLiteral("FORMA-1.10.0-win64-portable.zip"));
        QCOMPARE(p->sha256, QByteArray(64, 'a'));
        QVERIFY(!parseChecksums("garbage\n").has_value());
        QVERIFY(!parseChecksums(QByteArray(64, 'c') + "  FORMA-1.2.0-win64-setup.exe\n").has_value());
    }

    void comparesVersions() {
        QVERIFY(isNewer(QStringLiteral("1.1.0"), QStringLiteral("1.0.1")));
        QVERIFY(isNewer(QStringLiteral("1.10.0"), QStringLiteral("1.9.9")));
        QVERIFY(isNewer(QStringLiteral("2.0.0"), QStringLiteral("1.99.99")));
        QVERIFY(!isNewer(QStringLiteral("1.1.0"), QStringLiteral("1.1.0")));
        QVERIFY(!isNewer(QStringLiteral("1.0.9"), QStringLiteral("1.1.0")));
        QVERIFY(!isNewer(QStringLiteral(""), QStringLiteral("1.1.0")));
    }

    void feedOverrideOnlyForThisComputer() {
        qputenv("FORMA_UPDATE_FEED", "http://127.0.0.1:9/feed");
        QCOMPARE(defaultFeed(), QUrl(QStringLiteral("http://127.0.0.1:9/feed")));
        qputenv("FORMA_UPDATE_FEED", "https://example.com/feed");
        QVERIFY(defaultFeed().host() != QLatin1String("example.com"));
        qunsetenv("FORMA_UPDATE_FEED");
    }

    void findsNewerRelease() {
        FeedServer feed;
        // like GitHub: latest/download/<file> redirects to the newest release's file
        feed.routes[QStringLiteral("/forma/releases/latest/download/SHA256SUMS.txt")] = {302, {}, "/forma/releases/download/v9.9.9/SHA256SUMS.txt"};
        feed.routes[QStringLiteral("/forma/releases/download/v9.9.9/SHA256SUMS.txt")] = {200, sums(QStringLiteral("9.9.9"), "zip"), {}};
        QTemporaryDir tmp;
        Updater u(Updater::Options{QStringLiteral("1.1.0"), QUrl(feed.base()), tmp.filePath(QStringLiteral("staging")), tmp.path()});
        QVERIFY(u.configured());
        u.check(false);
        QCOMPARE(u.state(), QStringLiteral("checking"));
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("available"), 10000);
        QVERIFY(u.updateAvailable());
        QCOMPARE(u.latestVersion(), QStringLiteral("9.9.9"));
        QCOMPARE(u.releaseUrl(), feed.base() + QStringLiteral("/tag/v9.9.9"));
        QVERIFY(!u.lastChecked().isEmpty());
        QCOMPARE(feed.requests.size(), 2);
    }

    void upToDate() {
        FeedServer feed;
        feed.routes[QStringLiteral("/forma/releases/latest/download/SHA256SUMS.txt")] = {200, sums(QStringLiteral("1.1.0"), "zip"), {}};
        QTemporaryDir tmp;
        Updater u(Updater::Options{QStringLiteral("1.1.0"), QUrl(feed.base()), tmp.filePath(QStringLiteral("staging")), tmp.path()});
        u.check(true);
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("upToDate"), 10000);
        QVERIFY(!u.updateAvailable());
        QCOMPARE(u.latestVersion(), QStringLiteral("1.1.0"));
    }

    void failedCheck() {
        FeedServer feed;   // no routes: 404
        QTemporaryDir tmp;
        Updater u(Updater::Options{QStringLiteral("1.1.0"), QUrl(feed.base()), tmp.filePath(QStringLiteral("staging")), tmp.path()});
        u.check(false);   // automatic: stays quiet
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("idle"), 10000);
        u.check(true);    // asked for: explains
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("error"), 10000);
        QVERIFY2(u.message().contains(QLatin1String("404")), qPrintable(u.message()));
    }

    void downloadsVerifiesAndUnpacks() {
        FeedServer feed;
        const QByteArray zip = packageZip(QStringLiteral("9.9.9"));
        feed.routes[QStringLiteral("/forma/releases/latest/download/SHA256SUMS.txt")] = {200, sums(QStringLiteral("9.9.9"), zip), {}};
        feed.routes[QStringLiteral("/forma/releases/download/v9.9.9/FORMA-9.9.9-win64-portable.zip")] = {200, zip, {}};
        QTemporaryDir tmp;
        const QString app = tmp.filePath(QStringLiteral("FORMA"));
        writeFile(app + QStringLiteral("/forma-files.txt"), "FORMA.exe\nforma-files.txt\n");   // an installed release package
        Updater u(Updater::Options{QStringLiteral("1.1.0"), QUrl(feed.base()), tmp.filePath(QStringLiteral("staging")), app});
        QSignalSpy ready(&u, &Updater::readyToInstall);
        u.check(true);
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("available"), 10000);
        QCOMPARE(u.installProblem(), QString());
        u.download();
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("ready"), 20000);
        QCOMPARE(ready.count(), 1);
        QCOMPARE(u.progress(), 1.0);
        const QString exe = u.stagedExecutable();
        QVERIFY2(exe.endsWith(QLatin1String("/FORMA-9.9.9-win64/FORMA.exe")), qPrintable(exe));
        QCOMPARE(readFile(exe), QByteArray("new exe 9.9.9"));
        QVERIFY(QFile::exists(QFileInfo(exe).dir().filePath(QStringLiteral("platforms/qwindows.dll"))));
        QVERIFY(!QFile::exists(tmp.filePath(QStringLiteral("staging/9.9.9/FORMA-9.9.9-win64-portable.zip"))));   // ZIP removed after unpacking
        u.cancel();   // the user changed their mind: the unpacked files go
        QCOMPARE(u.state(), QStringLiteral("available"));
        QVERIFY(!QFileInfo::exists(tmp.filePath(QStringLiteral("staging/9.9.9"))));
    }

    void rejectsDamagedDownload() {
        FeedServer feed;
        const QByteArray zip = packageZip(QStringLiteral("9.9.9"));
        feed.routes[QStringLiteral("/forma/releases/latest/download/SHA256SUMS.txt")] = {200, sums(QStringLiteral("9.9.9"), zip + "x"), {}};
        feed.routes[QStringLiteral("/forma/releases/download/v9.9.9/FORMA-9.9.9-win64-portable.zip")] = {200, zip, {}};
        QTemporaryDir tmp;
        const QString app = tmp.filePath(QStringLiteral("FORMA"));
        writeFile(app + QStringLiteral("/forma-files.txt"), "FORMA.exe\n");
        Updater u(Updater::Options{QStringLiteral("1.1.0"), QUrl(feed.base()), tmp.filePath(QStringLiteral("staging")), app});
        u.check(true);
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("available"), 10000);
        u.download();
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("error"), 20000);
        QVERIFY2(u.message().contains(QLatin1String("checksum")), qPrintable(u.message()));
        QVERIFY(u.updateAvailable());   // the notice stays, so the user can try again
        QVERIFY(!QFileInfo::exists(tmp.filePath(QStringLiteral("staging/9.9.9"))));
    }

    void developerBuildDoesNotReplaceItself() {
        FeedServer feed;
        feed.routes[QStringLiteral("/forma/releases/latest/download/SHA256SUMS.txt")] = {200, sums(QStringLiteral("9.9.9"), "zip"), {}};
        QTemporaryDir tmp;   // no forma-files.txt: not a release package
        Updater u(Updater::Options{QStringLiteral("1.1.0"), QUrl(feed.base()), tmp.filePath(QStringLiteral("staging")), tmp.path()});
        u.check(true);
        QTRY_COMPARE_WITH_TIMEOUT(u.state(), QStringLiteral("available"), 10000);
        u.download();
        QCOMPARE(u.state(), QStringLiteral("error"));
        QVERIFY2(u.message().contains(QLatin1String("release package")), qPrintable(u.message()));
        QCOMPARE(feed.requests.size(), 1);   // nothing was downloaded
    }

    void refusesUnsafeArchiveEntries() {
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("evil.zip"));
        writeFile(zip, zipOf({{QStringLiteral("ok.txt"), "fine"}, {QStringLiteral("dir/../../evil.txt"), "outside"}}));
        const QString err = extractZip(zip, tmp.filePath(QStringLiteral("out")));
        QVERIFY2(err.contains(QLatin1String("safely")), qPrintable(err));
        QVERIFY(!QFile::exists(tmp.filePath(QStringLiteral("evil.txt"))));
        // Qt's ZIP reader already drops a leading "../"; such an entry must still not land outside
        writeFile(zip, zipOf({{QStringLiteral("../evil.txt"), "outside"}}));
        QVERIFY(!extractZip(zip, tmp.filePath(QStringLiteral("out1"))).isEmpty());
        QVERIFY(!QFile::exists(tmp.filePath(QStringLiteral("evil.txt"))));
        writeFile(zip, zipOf({{QStringLiteral("C:/evil.txt"), "drive"}}));
        QVERIFY(!extractZip(zip, tmp.filePath(QStringLiteral("out2"))).isEmpty());
    }

    void unpacksBackslashEntryNames() {
        // archives made by Windows PowerShell 5.1's Compress-Archive store "folder\file"
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("ps51.zip"));
        // (QZipWriter itself writes '/', so the separators are patched in the archive bytes; same length, and the CRCs cover only the data)
        QByteArray bytes = zipOf({{QStringLiteral("FORMA-9.9.9-win64/FORMA.exe"), "exe"}, {QStringLiteral("FORMA-9.9.9-win64/platforms/qwindows.dll"), "plugin"}});
        bytes.replace("FORMA-9.9.9-win64/", "FORMA-9.9.9-win64\\").replace("platforms/", "platforms\\");
        QVERIFY(bytes.contains("FORMA-9.9.9-win64\\platforms\\qwindows.dll"));
        writeFile(zip, bytes);
        const QString err = extractZip(zip, tmp.filePath(QStringLiteral("out")));
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(readFile(tmp.filePath(QStringLiteral("out/FORMA-9.9.9-win64/FORMA.exe"))), QByteArray("exe"));
        QCOMPARE(readFile(tmp.filePath(QStringLiteral("out/FORMA-9.9.9-win64/platforms/qwindows.dll"))), QByteArray("plugin"));
    }

    // An installed copy (package files, the installer's uninstall script, a project the user keeps
    // there) and an unpacked new version.
    static void makeInstall(const QString& target, const QString& staged) {
        writeFile(target + QStringLiteral("/FORMA.exe"), "old exe");
        writeFile(target + QStringLiteral("/Qt6Core.dll"), "old core");
        writeFile(target + QStringLiteral("/dropped.dll"), "only in the old version");
        writeFile(target + QStringLiteral("/platforms/qwindows.dll"), "old plugin");
        writeFile(target + QStringLiteral("/forma-files.txt"), "FORMA.exe\nQt6Core.dll\ndropped.dll\nplatforms/qwindows.dll\nforma-files.txt\n");
        writeFile(target + QStringLiteral("/uninstall.ps1"), "uninstaller");
        writeFile(target + QStringLiteral("/projects/mine.forma"), "user project");
        writeFile(staged + QStringLiteral("/FORMA.exe"), "new exe");
        writeFile(staged + QStringLiteral("/Qt6Core.dll"), "new core");
        writeFile(staged + QStringLiteral("/added.dll"), "only in the new version");
        writeFile(staged + QStringLiteral("/platforms/qwindows.dll"), "new plugin");
        writeFile(staged + QStringLiteral("/forma-files.txt"), "FORMA.exe\nQt6Core.dll\nadded.dll\nplatforms/qwindows.dll\nforma-files.txt\n");
    }

    void installReplacesProgramFolder() {
        QTemporaryDir tmp;
        const QString target = tmp.filePath(QStringLiteral("Programs/FORMA")), staged = tmp.filePath(QStringLiteral("updates/9.9.9/app/FORMA-9.9.9-win64"));
        makeInstall(target, staged);
        qint64 lastDone = 0, lastTotal = 0;
        const InstallResult r = installUpdate(staged, target, [&](qint64 d, qint64 t, const QString&) { lastDone = d; lastTotal = t; });
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(lastTotal > 0 && lastDone == lastTotal);
        QCOMPARE(readFile(target + QStringLiteral("/FORMA.exe")), QByteArray("new exe"));
        QCOMPARE(readFile(target + QStringLiteral("/platforms/qwindows.dll")), QByteArray("new plugin"));
        QVERIFY(QFile::exists(target + QStringLiteral("/added.dll")));
        QVERIFY(!QFile::exists(target + QStringLiteral("/dropped.dll")));                 // obsolete package file
        QCOMPARE(readFile(target + QStringLiteral("/uninstall.ps1")), QByteArray("uninstaller"));       // kept
        QCOMPARE(readFile(target + QStringLiteral("/projects/mine.forma")), QByteArray("user project")); // kept
        QVERIFY(!QFile::exists(target + QStringLiteral("/forma-update.marker")));
        QVERIFY(!QFileInfo::exists(target + QStringLiteral(".new-update")));
        QCOMPARE(QDir::cleanPath(r.backupDir), QDir::cleanPath(target + QStringLiteral(".old-update")));
        QCOMPARE(readFile(r.backupDir + QStringLiteral("/FORMA.exe")), QByteArray("old exe"));

        // the new version failed to start: the previous folder goes back
        QString err;
        QVERIFY2(restoreBackup(target, r.backupDir, &err), qPrintable(err));
        QCOMPARE(readFile(target + QStringLiteral("/FORMA.exe")), QByteArray("old exe"));
        QVERIFY(QFile::exists(target + QStringLiteral("/dropped.dll")));
        QVERIFY(!QFileInfo::exists(r.backupDir));
        QVERIFY(!QFileInfo::exists(target + QStringLiteral(".failed-update")));
    }

    void installLeavesFolderAloneWhenInUse() {
        QTemporaryDir tmp;
        const QString target = tmp.filePath(QStringLiteral("FORMA")), staged = tmp.filePath(QStringLiteral("stage"));
        makeInstall(target, staged);
        QFile busy(target + QStringLiteral("/Qt6Core.dll"));   // like a program that has the folder open
        QVERIFY(busy.open(QIODevice::ReadOnly));
        const InstallResult r = installUpdate(staged, target, {}, InstallOptions{2, 10});
        busy.close();
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains(QLatin1String("using files")), qPrintable(r.error));
        QCOMPARE(readFile(target + QStringLiteral("/FORMA.exe")), QByteArray("old exe"));
        QVERIFY(!QFileInfo::exists(target + QStringLiteral(".new-update")));
        QVERIFY(!QFileInfo::exists(target + QStringLiteral(".old-update")));
    }

    void installRefusesWrongFolders() {
        QTemporaryDir tmp;
        const QString target = tmp.filePath(QStringLiteral("FORMA")), staged = tmp.filePath(QStringLiteral("stage"));
        makeInstall(target, staged);
        QVERIFY(!installUpdate(staged, tmp.filePath(QStringLiteral("not-forma"))).ok);   // no FORMA.exe there
        QVERIFY(!installUpdate(target, target).ok);                                        // over itself
        QFile::remove(staged + QStringLiteral("/forma-files.txt"));
        QVERIFY(!installUpdate(staged, target).ok);                                        // incomplete package
        QCOMPARE(readFile(target + QStringLiteral("/FORMA.exe")), QByteArray("old exe"));
    }
};

QTEST_GUILESS_MAIN(TestUpdate)
#include "tst_update.moc"
