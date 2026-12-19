// Update check and self-update from GitHub releases (Windows).
//
// Check: one HTTPS request for SHA256SUMS.txt of the newest release
// (<FORMA_UPDATE_URL>/latest/download/SHA256SUMS.txt, a few hundred bytes). The version in the
// portable package's file name is compared with this build. The request carries no information
// about the user or their work; it is logged in forma.log like every other action.
//
// Update: the portable ZIP of that release is downloaded into the local data folder, its SHA-256
// is compared with SHA256SUMS.txt, and it is unpacked. The unpacked new FORMA.exe is then started
// with --apply-update: it waits for this process to exit, puts the new files in place of the
// program folder and starts the new version (UpdateInstall.cpp).
#pragma once
#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace forma {

namespace update {

/// A release's portable Windows package as listed in its SHA256SUMS.txt.
struct ReleasePackage {
    QString version;      // "1.2.0"
    QString fileName;     // "FORMA-1.2.0-win64-portable.zip"
    QByteArray sha256;    // lower-case hex
};

/// Picks the newest portable Windows package listed in a SHA256SUMS.txt file (LF or CRLF).
std::optional<ReleasePackage> parseChecksums(const QByteArray& text);
/// True when candidate is a higher x.y.z version than current.
bool isNewer(const QString& candidate, const QString& current);
/// Unpacks a ZIP archive into destDir. Entries with absolute paths, drive letters, ".." or links
/// are refused. progress(0..1) is called on the calling thread; cancel is polled between entries.
/// Returns an error message, or an empty string on success.
QString extractZip(const QString& zipPath, const QString& destDir,
                   const std::function<void(double)>& progress = {}, const std::atomic_bool* cancel = nullptr);
/// SHA-256 of a file as lower-case hex (empty if it cannot be read).
QByteArray sha256File(const QString& path);
/// Where releases come from: the build's FORMA_UPDATE_URL (empty: updates disabled), or the
/// FORMA_UPDATE_FEED environment variable when it points to this computer (tests).
QUrl defaultFeed();

/// Every release package lists its files here (relative paths, '/' separators). The installer
/// uses it to tell package files from files that the user or the installer added.
inline constexpr char kManifestName[] = "forma-files.txt";

} // namespace update

class Updater : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured CONSTANT)
    Q_PROPERTY(bool autoCheck READ autoCheck WRITE setAutoCheck NOTIFY autoCheckChanged)
    /// idle | checking | upToDate | available | downloading | preparing | ready | installing | error
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY stateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY stateChanged)
    Q_PROPERTY(QString releasesUrl READ releasesUrl CONSTANT)
    Q_PROPERTY(QString lastChecked READ lastChecked NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
public:
    struct Options {
        QString currentVersion;   // default: FORMA_VERSION
        QUrl feed;                // default: update::defaultFeed()
        QString stagingRoot;      // default: <local app data>/updates
        QString appDir;           // default: the folder of the running FORMA.exe
    };
    explicit Updater(QObject* parent = nullptr);
    explicit Updater(const Options& options, QObject* parent = nullptr);
    ~Updater() override;

    bool configured() const { return m_feed.isValid() && !m_feed.isEmpty(); }
    bool autoCheck() const;
    void setAutoCheck(bool on);
    QString state() const { return m_state; }
    bool updateAvailable() const { return m_package.has_value(); }
    QString currentVersion() const { return m_current; }
    QString latestVersion() const { return m_latest; }
    QString message() const { return m_message; }
    QString releaseUrl() const;
    QString releasesUrl() const { return m_feed.toString(QUrl::StripTrailingSlash); }
    QString lastChecked() const;
    double progress() const;
    QString progressText() const;

    /// Asks the release feed for the newest version. A failed automatic check stays silent
    /// (it is logged); a failed check the user asked for shows its reason.
    Q_INVOKABLE void check(bool userInitiated = true);
    /// Downloads, verifies and unpacks the available update; emits readyToInstall when done.
    Q_INVOKABLE void download();
    Q_INVOKABLE void cancel();
    /// Starts the new version's installer, which waits for this process to exit. The caller then
    /// closes FORMA. reopenFile (optional) is opened by the new version.
    Q_INVOKABLE bool installAndRestart(const QString& reopenFile);
    /// Why this copy cannot replace itself (developer build, folder without write access), or "".
    Q_INVOKABLE QString installProblem() const;

    /// Interactive sessions: check shortly after start and then every 12 hours (if enabled).
    void startAutomaticChecks();
    /// Interactive sessions, once the window is up: confirms a successful start to a waiting
    /// installer, reports a completed update and removes leftovers of earlier updates.
    void startupMaintenance();
    /// Removes unpacked downloads and program folders kept from earlier updates.
    void removeLeftovers();

    QString stagedExecutable() const { return m_stagedExe; }

signals:
    void stateChanged();
    void progressChanged();
    void autoCheckChanged();
    void readyToInstall();
    void notify(const QString& message, const QString& kind);   // info | warning | error

private:
    QNetworkAccessManager* nam();
    void setState(const QString& s, const QString& message = {});
    void fail(const QString& message);
    void onCheckFinished();
    void onDownloadFinished();
    void prepare();
    void clearDownload(bool removeFiles);
    QUrl feedUrl(const QString& path) const;

    QString m_current;
    QUrl m_feed;
    QString m_stagingRoot;
    QString m_appDir;
    QString m_state = QStringLiteral("idle");
    QString m_message;
    QString m_latest;
    std::optional<update::ReleasePackage> m_package;
    bool m_userCheck = false;

    QNetworkAccessManager* m_nam = nullptr;
    QPointer<QNetworkReply> m_reply;
    std::unique_ptr<QFile> m_file;
    QString m_stageDir;
    QString m_stagedExe;
    qint64 m_received = 0;
    qint64 m_total = 0;
    double m_prepProgress = 0.0;
    std::shared_ptr<std::atomic_bool> m_cancelPrep;
    QTimer* m_timer = nullptr;
};

} // namespace forma
