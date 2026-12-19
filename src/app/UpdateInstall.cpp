#include "UpdateInstall.h"
#include "Updater.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace forma::update {

namespace {

const char kMarker[] = "forma-update.marker";   // written into <folder>.new-update while it is assembled

QString tr(const char* s) { return QCoreApplication::translate("UpdateInstall", s); }
QString native(const QString& p) { return QDir::toNativeSeparators(p); }

bool sameOrInside(const QString& path, const QString& dir) {
    return path.compare(dir, Qt::CaseInsensitive) == 0 || path.startsWith(dir + QLatin1Char('/'), Qt::CaseInsensitive);
}

bool renameWithRetry(const QString& from, const QString& to, const InstallOptions& o) {
    const int attempts = std::max(1, o.renameAttempts);
    for (int i = 0; i < attempts; ++i) {
        if (QDir().rename(from, to)) return true;
        if (i + 1 < attempts) QThread::msleep(o.retryDelayMs);
    }
    return false;
}

QStringList relativeFiles(const QString& dir) {
    QStringList out;
    const QDir base(dir);
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) out << base.relativeFilePath(it.next());
    return out;
}

QSet<QString> lowerSet(const QStringList& l) {
    QSet<QString> s;
    for (const QString& x : l) s.insert(x.toLower());
    return s;
}

QSet<QString> readManifest(const QString& dir) {
    QSet<QString> s;
    QFile f(QDir(dir).filePath(QLatin1String(kManifestName)));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return s;
    for (const QByteArray& line : f.readAll().split('\n')) {
        QString p = QString::fromUtf8(line).trimmed();
        p.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (!p.isEmpty() && !p.startsWith(QLatin1Char('#'))) s.insert(p.toLower());
    }
    return s;
}

// <folder>.new-update / .old-update / .failed-update left by an interrupted update
bool isLeftover(const QString& dir) {
    const QString n = QFileInfo(dir).fileName();
    const bool named = n.endsWith(QLatin1String(".new-update")) || n.endsWith(QLatin1String(".old-update")) || n.endsWith(QLatin1String(".failed-update"));
    const QDir d(dir);
    return named && (d.exists(QLatin1String(kMarker)) || d.exists(QStringLiteral("FORMA.exe")) || d.isEmpty());
}

} // namespace

InstallResult installUpdate(const QString& stagedDir, const QString& targetDir, const InstallProgress& progress, const InstallOptions& o) {
    InstallResult r;
    const QString target = QDir::cleanPath(QFileInfo(targetDir).absoluteFilePath());
    const QString staged = QDir::cleanPath(QFileInfo(stagedDir).absoluteFilePath());
    auto report = [&](qint64 done, qint64 total, const QString& status) { if (progress) progress(done, total, status); };

    if (!QFileInfo::exists(target + QStringLiteral("/FORMA.exe"))) {
        r.error = tr("%1 is not a FORMA program folder.").arg(native(target));
        return r;
    }
    if (!QFileInfo::exists(staged + QStringLiteral("/FORMA.exe")) || !QFileInfo::exists(staged + QLatin1Char('/') + QLatin1String(kManifestName))) {
        r.error = tr("The new version is incomplete.");
        return r;
    }
    if (QDir(target).isRoot() || sameOrInside(staged, target) || sameOrInside(target, staged)) {
        r.error = tr("The new version cannot be installed over its own folder.");
        return r;
    }
    const QString fresh = target + QStringLiteral(".new-update");
    const QString backup = target + QStringLiteral(".old-update");
    for (const QString& d : {fresh, backup}) {
        if (!QFileInfo::exists(d)) continue;
        if (!isLeftover(d) || !QDir(d).removeRecursively()) {
            r.error = tr("%1 is left over from an earlier update. Delete it and update again.").arg(native(d));
            return r;
        }
    }

    // 1. assemble the new program folder next to the current one
    if (!QDir().mkpath(fresh)) {
        r.error = tr("Could not create %1.").arg(native(fresh));
        return r;
    }
    { QFile m(fresh + QLatin1Char('/') + QLatin1String(kMarker)); if (m.open(QIODevice::WriteOnly)) m.close(); }
    const QStringList files = relativeFiles(staged);
    const QSet<QString> newFiles = lowerSet(files);
    const QSet<QString> oldPackage = readManifest(target);
    QStringList keep;   // not part of the old package: the uninstall script, files the user keeps here
    qint64 total = 0;
    for (const QString& f : files) total += QFileInfo(staged + QLatin1Char('/') + f).size();
    for (const QString& f : relativeFiles(target)) {
        const QString k = f.toLower();
        if (newFiles.contains(k)) continue;
        if (!oldPackage.isEmpty() && oldPackage.contains(k)) continue;   // a file of the old version that the new one dropped
        keep << f;
        total += QFileInfo(target + QLatin1Char('/') + f).size();
    }
    qint64 done = 0;
    auto copyAll = [&](const QString& from, const QStringList& list) {
        for (const QString& f : list) {
            const QString src = from + QLatin1Char('/') + f, dst = fresh + QLatin1Char('/') + f;
            if (!QDir().mkpath(QFileInfo(dst).path()) || (QFileInfo::exists(dst) && !QFile::remove(dst)) || !QFile::copy(src, dst)) {
                r.error = tr("Could not copy %1 to %2.").arg(native(src), native(fresh));
                return false;
            }
            done += QFileInfo(src).size();
            report(done, total, tr("Copying files\u2026"));
        }
        return true;
    };
    if (!copyAll(staged, files) || !copyAll(target, keep)) {
        QDir(fresh).removeRecursively();
        return r;
    }

    // 2. swap the folders
    report(total, total, tr("Replacing the program folder\u2026"));
    if (!renameWithRetry(target, backup, o)) {
        QDir(fresh).removeRecursively();
        r.error = tr("Another program is using files in %1 (for example a File Explorer or command prompt window open in "
                     "that folder). Close it and update again.").arg(native(target));
        return r;
    }
    if (!renameWithRetry(fresh, target, o)) {
        const bool back = renameWithRetry(backup, target, o);
        QDir(fresh).removeRecursively();
        r.error = back ? tr("Could not move the new version into place.")
                       : tr("Could not move the new version into place. The previous version is in %1.").arg(native(backup));
        return r;
    }
    QFile::remove(target + QLatin1Char('/') + QLatin1String(kMarker));
    r.ok = true;
    r.backupDir = backup;
    return r;
}

bool restoreBackup(const QString& targetDir, const QString& backupDir, QString* error, const InstallOptions& o) {
    const QString target = QDir::cleanPath(QFileInfo(targetDir).absoluteFilePath());
    const QString failed = target + QStringLiteral(".failed-update");
    if (QFileInfo::exists(failed) && !QDir(failed).removeRecursively()) {
        if (error) *error = tr("Could not remove %1.").arg(native(failed));
        return false;
    }
    if (QFileInfo::exists(target) && !renameWithRetry(target, failed, o)) {
        if (error) *error = tr("Could not move the new version out of %1.").arg(native(target));
        return false;
    }
    if (!renameWithRetry(backupDir, target, o)) {
        renameWithRetry(failed, target, o);
        if (error) *error = tr("Could not move the previous version back into %1.").arg(native(target));
        return false;
    }
    QDir(failed).removeRecursively();
    return true;
}

// ------------------------------------------------------------------ --apply-update
namespace {

QFile* g_updateLog = nullptr;

void logLine(const QString& s) {
    const QByteArray line = (QDateTime::currentDateTime().toString(Qt::ISODate) + QStringLiteral(" ") + s + QLatin1Char('\n')).toUtf8();
    fputs(line.constData(), stderr);
    if (g_updateLog) { g_updateLog->write(line); g_updateLog->flush(); }
}

void addCleanup(const QString& dir) {
    QSettings s;
    QStringList l = s.value(QStringLiteral("updates/cleanup")).toStringList();
    if (!l.contains(dir)) l << dir;
    s.setValue(QStringLiteral("updates/cleanup"), l);
}

#ifdef Q_OS_WIN
// Windows' own progress window (IProgressDialog), shown while the old FORMA closes and the files are swapped.
class ProgressWindow {
public:
    explicit ProgressWindow(const QString& title) {
        m_com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        if (FAILED(CoCreateInstance(CLSID_ProgressDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_pd)))) { m_pd = nullptr; return; }
        m_pd->SetTitle(L"FORMA");
        setLine(1, title);
        m_pd->StartProgressDialog(nullptr, nullptr, PROGDLG_NORMAL | PROGDLG_NOCANCEL | PROGDLG_NOMINIMIZE, nullptr);
        m_pd->SetProgress64(0, 1);
    }
    ~ProgressWindow() { stop(); if (m_com) CoUninitialize(); }
    void status(const QString& s) { setLine(2, s); }
    void progress(qint64 done, qint64 total) { if (m_pd && total > 0) m_pd->SetProgress64(ULONGLONG(done), ULONGLONG(total)); }
    void stop() { if (m_pd) { m_pd->StopProgressDialog(); m_pd->Release(); m_pd = nullptr; } }
private:
    void setLine(DWORD n, const QString& s) { if (m_pd) m_pd->SetLine(n, reinterpret_cast<const wchar_t*>(s.utf16()), FALSE, nullptr); }
    IProgressDialog* m_pd = nullptr;
    bool m_com = false;
};

void showMessage(const QString& text, bool error) {
    MessageBoxW(nullptr, reinterpret_cast<const wchar_t*>(text.utf16()), L"FORMA",
                MB_OK | MB_SETFOREGROUND | MB_TOPMOST | (error ? MB_ICONERROR : MB_ICONINFORMATION));
}

// waits for a process to exit; false on timeout (a process that is already gone counts as exited)
bool waitForExit(qint64 pid, int timeoutMs) {
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
    if (!h) return true;
    const DWORD w = WaitForSingleObject(h, DWORD(timeoutMs));
    CloseHandle(h);
    return w != WAIT_TIMEOUT;
}

// Settings > Apps shows the installed version: keep it current when the installer's copy is updated
void updateUninstallEntry(const QString& target, const QString& version) {
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FORMA"), QSettings::NativeFormat);
    const QString loc = QDir::cleanPath(QDir::fromNativeSeparators(reg.value(QStringLiteral("InstallLocation")).toString()));
    if (loc.isEmpty() || loc.compare(target, Qt::CaseInsensitive) != 0) return;
    qint64 bytes = 0;
    QDirIterator it(target, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) { it.next(); bytes += it.fileInfo().size(); }
    reg.setValue(QStringLiteral("DisplayVersion"), version);
    reg.setValue(QStringLiteral("EstimatedSize"), int(bytes / 1024));
    logLine(QStringLiteral("Settings > Apps entry now shows %1").arg(version));
}
#endif

qint64 launch(const QString& dir, const QString& openFile) {
    QStringList args;
    if (!openFile.isEmpty()) args << openFile;
    qint64 pid = 0;
    if (!QProcess::startDetached(QDir(dir).filePath(QStringLiteral("FORMA.exe")), args, dir, &pid)) return 0;
    return pid;
}

} // namespace

int runUpdateInstaller(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("FORMA"));
    QCoreApplication::setApplicationName(QStringLiteral("FORMA"));
    const QStringList a = app.arguments();
    auto value = [&](const char* flag) { const int i = a.indexOf(QLatin1String(flag)); return i >= 0 && i + 1 < a.size() ? a[i + 1] : QString(); };
    const QString target = QDir::cleanPath(QDir::fromNativeSeparators(value("--apply-update")));
    const qint64 waitPid = value("--wait-pid").toLongLong();
    const QString from = value("--from-version");
    const QString to = value("--to-version").isEmpty() ? QStringLiteral(FORMA_VERSION) : value("--to-version");
    const QString openFile = value("--open");

    const QString logDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(logDir);
    QFile log(QDir(logDir).filePath(QStringLiteral("update.log")));
    if (log.open(QIODevice::Append | QIODevice::Text)) {
        if (log.size() > 1 << 20) log.resize(0);
        g_updateLog = &log;
    }
    logLine(QStringLiteral("installing FORMA %1 from %2 into %3 (replacing %4)").arg(to, native(QCoreApplication::applicationDirPath()), native(target), from));
#ifndef Q_OS_WIN
    logLine(QStringLiteral("self-update is implemented for Windows only"));
    return 1;
#else
    ProgressWindow window(tr("Updating FORMA to %1").arg(to));
    window.status(tr("Waiting for FORMA to close\u2026"));
    if (waitPid > 0 && !waitForExit(waitPid, 120000)) {
        logLine(QStringLiteral("FORMA (process %1) did not exit; nothing was changed").arg(waitPid));
        window.stop();
        showMessage(tr("FORMA did not close, so the update to %1 was not installed. Close FORMA and choose the update again.").arg(to), true);
        return 1;
    }

    const InstallResult r = installUpdate(QCoreApplication::applicationDirPath(), target,
        [&](qint64 done, qint64 total, const QString& status) { window.status(status); window.progress(done, total); });
    if (!r.ok) {
        logLine(QStringLiteral("not installed: ") + r.error);
        window.stop();
        showMessage(tr("FORMA %1 could not be installed.\n\n%2\n\nFORMA %3 opens again.").arg(to, r.error, from), true);
        launch(target, openFile);
        return 1;
    }
    logLine(QStringLiteral("program folder replaced; previous version kept in ") + native(r.backupDir));
    updateUninstallEntry(target, to);
    {
        QSettings s;
        s.setValue(QStringLiteral("updates/justUpdatedFrom"), from);
        s.remove(QStringLiteral("updates/startedPid"));
        s.sync();
    }

    // start the new version and wait until its window is up (it records its process id)
    window.status(tr("Starting FORMA %1\u2026").arg(to));
    const qint64 pid = launch(target, openFile);
    bool started = false, crashed = false;
    DWORD exitCode = 0;
    if (pid > 0) {
        HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 90000) {
            if (QSettings().value(QStringLiteral("updates/startedPid")).toLongLong() == pid) { started = true; break; }
            if (h && WaitForSingleObject(h, 250) == WAIT_OBJECT_0) {
                GetExitCodeProcess(h, &exitCode);
                started = exitCode == 0;   // closed by the user right away
                crashed = exitCode != 0;
                break;
            }
            if (!h) QThread::msleep(250);
        }
        if (h) CloseHandle(h);
    } else {
        crashed = true;
    }
    window.stop();

    if (crashed) {
        logLine(QStringLiteral("FORMA %1 did not start (exit code 0x%2); restoring %3").arg(to).arg(qulonglong(exitCode), 0, 16).arg(from));
        QString err;
        if (restoreBackup(target, r.backupDir, &err)) {
            logLine(QStringLiteral("FORMA %1 restored").arg(from));
            QSettings().remove(QStringLiteral("updates/justUpdatedFrom"));
            updateUninstallEntry(target, from);
            showMessage(tr("FORMA %1 did not start on this computer, so FORMA %2 was restored.").arg(to, from), true);
            launch(target, openFile);
        } else {
            logLine(QStringLiteral("restore failed: ") + err);
            showMessage(tr("FORMA %1 did not start, and the previous version could not be restored: %2\nIt is in %3.")
                            .arg(to, err, native(r.backupDir)), true);
        }
        return 2;
    }
    if (started && QDir(r.backupDir).removeRecursively()) {
        logLine(QStringLiteral("FORMA %1 started; previous version removed").arg(to));
    } else {
        // the new version removes it at a later start
        addCleanup(r.backupDir);
        logLine(QStringLiteral("FORMA %1 %2; previous version left for later removal").arg(to, started ? QStringLiteral("started") : QStringLiteral("has not confirmed its start yet")));
    }
    return 0;
#endif
}

} // namespace forma::update
