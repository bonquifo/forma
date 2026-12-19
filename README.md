# FORMA

FORMA is a desktop CAD application for atomic structures: crystals, molecules, particles, atomic
orbitals and nuclei. It runs entirely on your computer, needs no account and makes no network
connections. It renders with Vulkan or Direct3D, with a CUDA path tracer on NVIDIA GPUs.

## Download

Windows 10/11 (64-bit) builds are on the [Releases](../../releases) page:

* `FORMA-<version>-win64-setup.exe` installs for the current user (no administrator rights).
* `FORMA-<version>-win64-portable.zip` runs from any folder.

The [user guide](docs/USER_GUIDE.md) covers the application; the [test report](docs/TEST_REPORT.md)
records what was verified and on which hardware.

## Building from source

Requirements: Windows 10/11 x64, Visual Studio 2022 or newer with the C++ x64 tools, CMake 3.28+,
Python 3.12 and network access for the first dependency download. All dependencies are pinned and
checksum-verified (`deps.lock.json`).

```powershell
python -m pip install py7zr==1.1.4
python tools\bootstrap_qt.py                       # Qt 6.12.1 binaries into .deps\qt
powershell -File tools\bootstrap_deps.ps1          # zlib, Boost, Gemmi, RDKit from source into .deps\
powershell -File tools\bootstrap_cuda.ps1          # optional: CUDA 13.5 compiler for the GPU path tracer
$env:CUDA_PATH = "$PWD\.deps\cuda"                 # or an installed CUDA 13.x toolkit
powershell -File tools\bootstrap_vulkan_headers.ps1 # only without the Vulkan SDK: headers Qt's Vulkan classes need
powershell -File tools\build.ps1                   # build\release\FORMA.exe
powershell -File tools\test.ps1 -Gui               # unit, integration and GUI tests
powershell -File tools\package.ps1                 # dist\: portable folder, ZIP and installer
```

Without a CUDA toolkit the build still succeeds; path tracing then runs on the CPU.

## Continuous integration and releases

[`.github/workflows/windows.yml`](.github/workflows/windows.yml) builds FORMA on every push to
`master` and on pull requests, runs the tests (GUI tests on Windows' software rasterizer, because
the runners have no GPU) and uploads the portable ZIP and installer as a workflow artifact.

To publish a release:

1. Set the version in `CMakeLists.txt` (`project(FORMA VERSION X.Y.Z ...)`). The executable, the
   installer and the package names all take it from there.
2. Commit, then tag and push: `git tag vX.Y.Z` and `git push origin vX.Y.Z`.

The workflow checks that the tag matches the version, builds and tests, then creates the GitHub
release with the installer, the portable ZIP and `SHA256SUMS.txt`. The binaries are not
code-signed.

Dependencies are cached between runs. The first run, or the first after a change to
`tools/bootstrap_*.ps1` or the MSVC toolset family, compiles RDKit and takes much longer.
