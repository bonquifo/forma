"""Download a pinned Qt 6 MSVC binary set into .deps/qt (development only).

Usage:  .deps/venv/Scripts/python tools/bootstrap_qt.py

Fetches the official Qt online-repository archives over HTTPS, verifies the
published SHA-1 for each archive, and extracts them with py7zr. Nothing is
uploaded. (The installed application's only network access is its update check.)
"""
from __future__ import annotations

import hashlib
import sys
import urllib.request
from pathlib import Path

QT_VERSION = "6.12.1"
QT_TAG = "6121"
BUILD_STAMP = "6.12.1-0-202611180427"
PLATFORM = "Windows-Windows_11_24H2-MSVC2022-Windows-Windows_11_24H2-X86_64"
REPO = f"https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_{QT_TAG}/qt6_{QT_TAG}_msvc2022_64/"

PACKAGES = {
    f"qt.qt6.{QT_TAG}.win64_msvc2022_64": ["qtbase", "qtdeclarative", "qtsvg", "qttools", "qttranslations"],
    f"qt.qt6.{QT_TAG}.addons.qtshadertools.win64_msvc2022_64": ["qtshadertools"],
    f"qt.qt6.{QT_TAG}.addons.qtimageformats.win64_msvc2022_64": ["qtimageformats"],
}
EXTRA = {f"qt.qt6.{QT_TAG}.win64_msvc2022_64": [f"{BUILD_STAMP}opengl32sw-64-mesa_11_2_2-signed_sha256.7z"]}

ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / ".deps" / "qt"
CACHE = ROOT / ".deps" / "downloads"


def fetch(url: str, target: Path) -> None:
    if target.exists() and target.stat().st_size > 0:
        return
    tmp = target.with_suffix(target.suffix + ".part")
    print("GET", url, flush=True)
    with urllib.request.urlopen(url, timeout=120) as r, open(tmp, "wb") as f:
        while chunk := r.read(1 << 20):
            f.write(chunk)
    tmp.replace(target)


def sha1(path: Path) -> str:
    h = hashlib.sha1()
    with open(path, "rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    import py7zr  # noqa: deferred import so --help works without it

    CACHE.mkdir(parents=True, exist_ok=True)
    DEST.mkdir(parents=True, exist_ok=True)
    archives: list[tuple[str, str]] = []
    for pkg, mods in PACKAGES.items():
        for m in mods:
            archives.append((pkg, f"{BUILD_STAMP}{m}-{PLATFORM}.7z"))
    for pkg, names in EXTRA.items():
        for n in names:
            archives.append((pkg, n))

    for pkg, name in archives:
        url = REPO + pkg + "/" + name
        local = CACHE / name
        fetch(url, local)
        expected = urllib.request.urlopen(url + ".sha1", timeout=60).read().decode().split()[0].strip()
        actual = sha1(local)
        if actual != expected:
            local.unlink(missing_ok=True)
            print(f"SHA-1 mismatch for {name}: {actual} != {expected}", file=sys.stderr)
            return 2
        stamp = DEST / (".extracted-" + name)
        if not stamp.exists():
            print("extract", name, flush=True)
            with py7zr.SevenZipFile(local, "r") as z:
                z.extractall(DEST)
            stamp.write_text(expected)
    # Qt >= 6.12 repository archives extract straight into the prefix.
    prefix = DEST
    sw = DEST / "opengl32sw.dll"
    if sw.exists():
        (DEST / "bin").mkdir(exist_ok=True)
        sw.replace(DEST / "bin" / "opengl32sw.dll")
    # Minimal qt.conf so qmake/qtpaths report the relocated prefix.
    conf = prefix / "bin" / "qt.conf"
    if prefix.exists() and not conf.exists():
        conf.write_text("[Paths]\nPrefix = ..\n")
    print("Qt prefix:", prefix)
    return 0


if __name__ == "__main__":
    sys.exit(main())
