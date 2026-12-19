// Installs a downloaded FORMA release in place of the running copy's program folder.
//
// The new version's FORMA.exe runs this from its unpacked download folder ("FORMA.exe
// --apply-update <program folder> --wait-pid <pid> ..."), so no file of the program folder is in
// use while it works:
//   1. wait for the old FORMA process to exit;
//   2. copy the new files next to the program folder (<folder>.new-update) and add the files of
//      the old folder that are not part of the old package (the installer's uninstall script and
//      anything the user keeps there), using the package file list (forma-files.txt);
//   3. swap the folders with two renames (<folder> -> <folder>.old-update, new -> <folder>);
//   4. start the new version and wait until it reports that its window is up; if it exits with an
//      error before that, put the old folder back and start the old version again;
//   5. remove the old folder.
#pragma once
#include <QString>
#include <functional>

namespace forma::update {

struct InstallResult {
    bool ok = false;
    QString error;
    QString backupDir;   // the previous program folder, kept until the new version has started
};

struct InstallOptions {
    int renameAttempts = 40;   // a virus scanner or indexer may hold files briefly
    int retryDelayMs = 500;
};

/// progress(done, total, status) reports copied bytes.
using InstallProgress = std::function<void(qint64 done, qint64 total, const QString& status)>;

/// Steps 2 and 3 above. On failure the program folder is unchanged.
InstallResult installUpdate(const QString& stagedDir, const QString& targetDir,
                            const InstallProgress& progress = {}, const InstallOptions& options = {});
/// Puts the previous program folder back (after the new version failed to start).
bool restoreBackup(const QString& targetDir, const QString& backupDir, QString* error = nullptr, const InstallOptions& options = {});
/// Entry point for "FORMA.exe --apply-update ...": returns the process exit code.
int runUpdateInstaller(int argc, char** argv);

} // namespace forma::update
