FORMA @FORMA_VERSION@ for Windows (64-bit)
================================

FORMA is a desktop CAD application for atomic structures, molecules, crystals,
atomic orbitals and nuclei.

Running
-------
Portable folder: start FORMA.exe. Nothing needs to be installed and no
administrator rights are needed. Settings, recent files and autosaves are kept in
your user profile (%LOCALAPPDATA%\FORMA and HKEY_CURRENT_USER\Software\FORMA).

Installer: FORMA-@FORMA_VERSION@-win64-setup.exe installs for the current user into
%LOCALAPPDATA%\Programs\FORMA, adds a Start Menu shortcut and opens .forma files
with FORMA. Uninstall it from Settings > Apps > Installed apps.

Requirements
------------
Windows 10 or 11, 64-bit. A GPU with Vulkan, Direct3D 11/12 or OpenGL support is
recommended. FORMA falls back to software rendering if no GPU driver works.

Updates
-------
FORMA checks its releases page on github.com for a newer version when it starts
and every 12 hours. When there is one, the title bar shows "New update
available!": one click downloads it, verifies its checksum, installs it in place
and restarts FORMA. The check sends nothing about you or your work and can be
turned off in Edit > Preferences > Updates. FORMA makes no other network
connections and collects no data.

Documents
---------
docs\USER_GUIDE.md          how to use FORMA
docs\SHORTCUTS.md           keyboard and mouse reference
docs\PROJECT_SCHEMA.md      the .forma project file format
docs\THIRD_PARTY_NOTICES.md components and licenses (full texts in licenses\)
LICENSE.txt                 FORMA's license (MIT)
docs\TEST_REPORT.md         test, benchmark and screenshot results for this build
deps.lock.json              exact dependency versions and archive checksums
