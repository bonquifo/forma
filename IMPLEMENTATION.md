# FORMA — implementation log and milestone checklist

Authoritative brief: `FORMA-Opus.md` (with `START-HERE.md`), kept outside this repository
(reference PNGs copied to `docs/references/` for side-by-side comparison only — never used as UI output).

## Environment (inspected 2026-12-18)

| Item | Found |
|---|---|
| OS | Windows 11 Home 10.0.26300 x64 |
| CPU / RAM | AMD Ryzen 9 9950X 16C/32T, 125.6 GB |
| GPU | NVIDIA GeForce RTX 5090 (driver 32.0.16.2147), AMD Radeon iGPU; display 3840×2160 |
| Compiler | Visual Studio 2026 Community (MSVC 14.50.35717), VS 2022 (14.44) |
| Build | CMake 4.4.2, Ninja (bundled with VS 2026) |
| Vulkan | Vulkan SDK 1.4.350.0 (glslc, validation layers) |
| CUDA | CUDA 13.5.1 compiler subset from NVIDIA redistributables (`tools\bootstrap_cuda.ps1`; build time only, optional); CUDA Toolkit 13.1 also installed. NVIDIA driver 621.47 (CUDA 13.5 driver API) |
| Python | 3.11.9 (dev-time tooling only, private venv `.deps/venv`) |

## Stack decisions

* C++20, Qt 6.12.1 (Quick/QML, Quick Controls Basic as a base for a custom FORMA style, ShaderTools, Svg).
* Viewport: `QQuickRhiItem` + QRhi. Default backend **Vulkan**; automatic fallback order Vulkan → D3D12 → OpenGL 3.3 →
  D3D12 on WARP (software, no GPU driver) → D3D11. Qt's bundled Mesa llvmpipe is OpenGL 3.0 only and is not used or shipped.
  No hardware ray tracing is required anywhere.
* High-quality stills: a real progressive path tracer (BVH, area/environment light, PCG RNG, configurable samples, transparent
  background). One kernel source (`src/render/PtKernel.h`) is compiled for the CPU and, when the CUDA toolkit is found at build
  time, for NVIDIA GPUs (`PtCuda.cu`, sm_75–sm_120 SASS + PTX, static cudart: no CUDA DLL or toolkit at run time). Same
  per-pixel random streams on both devices; CUDA falls back to the CPU on any device error. Raster output is always labelled “Raster”.
* GPU detection: DXGI adapters + NVML from the NVIDIA driver (loaded from System32 only) → NVIDIA performance tier
  (Ultra/High/Medium/Low from FP32 throughput, memory floors, pre-Turing cap) → `RenderProfile` (MSAA, shadow map, SSAO samples,
  volume steps, orbital grids, point budgets, path-tracer bounces). Integrated GPUs are recognised through DXCore (D3D12 UMA as
  the fallback) and budget shared system memory (up to half of RAM). Non-NVIDIA GPUs are measured instead of classified
  (`GpuCalibration`): reference frames (silicon, orbital) at 1080p per tier, Minimal upwards, with GPU timestamps on a private
  QRhi; the highest tier within its frame budget wins; cached in QSettings per GPU, driver version and backend. A fifth tier,
  Minimal (no MSAA, 60 fps target, render scale down to 35 %), serves entry-level integrated graphics and WARP. Adapter
  choice: `--gpu` / `FORMA_GPU`, the Preferences setting, Windows' per-app "Power saving" preference, then NVIDIA → discrete →
  integrated. Adapter selection is passed to Qt (`QT_D3D_ADAPTER_INDEX`, `QT_VK_PHYSICAL_DEVICE_INDEX` matched by LUID); Optimus/PowerXpress
  exports request the discrete GPU. Dynamic resolution while navigating uses GPU timestamps against the display refresh.
* Chemistry: RDKit Release_2026_09_3 (BSD-3) static, built from source (SMILES, sanitization, hydrogens, ETKDG, MMFF94/UFF).
* Crystallography: Gemmi v0.7.5 (MPL-2.0) for CIF parsing and space-group operations.
* Boost 1.90.0 (BSL-1.0) headers subset for RDKit.
* Self-update (`src/app/Updater.*`, `UpdateInstall.*`, Qt Network with the Schannel TLS backend only): the app reads
  `<FORMA_UPDATE_URL>/latest/download/SHA256SUMS.txt` (GitHub redirects to the newest release), takes the version from the
  portable ZIP's name, and on request downloads that ZIP, checks its SHA-256 against the same file and unpacks it (no absolute,
  drive, `..` or symlink entries) into `%LOCALAPPDATA%\FORMA\FORMA\updates\<version>`. It then starts the new `FORMA.exe
  --apply-update <program folder> --wait-pid <pid> ...` and quits. The new version waits for the old process, copies itself to
  `<folder>.new-update` with every file the old `forma-files.txt` manifest does not list (user files, `uninstall.ps1`), swaps
  the folders by renaming, updates the per-user uninstall entry, and starts the new app. It removes the old folder once the new
  app reports a rendered frame, and restores it if the new app exits first. Automatic checks start 8 s after launch and repeat
  every 12 h; they can be turned off in Preferences, and an empty `FORMA_UPDATE_URL` builds FORMA without any. Packages are
  not signed: integrity rests on HTTPS and the release's checksum file.
* Own code: element data, bond perception, crystal lattice/reciprocal/supercell/minimum image, hydrogenic orbitals, marching cubes,
  XYZ/SDF/PDB/Cube/GLB/.forma adapters, renderer, path tracer, CAD interaction.

Canonical units: **Ångström** for all model coordinates (double precision). Orbital/volume objects store their grid in **bohr (a₀)**
with explicit unit tags; conversions happen only in `core/Units.h` (a₀ = 0.529177210544 Å, CODATA 2022).

## Commands

```powershell
# one-time bootstrap (development machine, network needed once)
py -3.11 -m venv .deps\venv; .deps\venv\Scripts\pip install aqtinstall py7zr numpy rdkit gemmi pillow
.deps\venv\Scripts\python tools\bootstrap_qt.py          # pinned Qt 6.12.1 MSVC binaries -> .deps\qt
powershell -File tools\bootstrap_deps.ps1                 # Boost subset, Gemmi, RDKit -> .deps\
# configure / build / test / package
powershell -File tools\build.ps1 -Preset release          # cmake --preset release && cmake --build
powershell -File tools\test.ps1                           # ctest (unit, controller integration, GUI smoke)
powershell -File tools\make_screenshots.ps1               # docs\screenshots + reference comparisons
powershell -File tools\package.ps1                        # portable zip + installer under dist\
```

## Milestones

- [x] M0  Bootstrap: deps pinned & built (`deps.lock.json` with archive SHA-256), CMake presets, project skeleton, this log
- [x] M1  Native shell + real silicon scene, orbit, selection, inspector, undoable section edit, first screenshot
- [x] M2  Document/persistence/history, measurements, constraints, camera tools, comparison, scene management, crystal & particle tools
- [x] M3  Molecular editing, chemistry validation, surface & ribbon, relaxation, import/export, verified on known structures
- [x] M4  Orbitals, volume data, nucleus, scale drill-down, all launch scenes, rendering polish, keyboard/DPI/accessibility
- [x] M5  Tests, profiling, visual fidelity iteration, Release installer + portable archive, clean-environment launch check

## Current state (2026-12-19)

* Build: `cmake --preset release && cmake --build --preset release` → `build\release\FORMA.exe`.
* Tests: `ctest --test-dir build\release` → 12/12 (106 test functions in 8 QtTest suites, 15 cross-backend and cross-GPU image
  comparisons and 3 screenshot smoke runs; label `gui` = controller integration tests, backend comparisons and smoke runs). Details in `docs/TEST_REPORT.md`.
* Screenshots: `tools\make_screenshots.ps1` → `docs/screenshots/` (15 captures) and `docs/screenshots/compare/` (refs 01–06 side by side).
* Packages: `tools\package.ps1` → `dist\FORMA-<version>-win64\` (portable folder with the `forma-files.txt` manifest), `-portable.zip`,
  `-setup.exe` (IExpress + per-user `packaging/install.ps1`, uninstall via Settings ▸ Apps), `SHA256SUMS.txt`,
  `clean-launch-check.txt`. ZIPs are written with `/` in entry names (`tools/ziputil.ps1`). Not signed. CI publishes the packages
  of a version tag as a GitHub release, which installed copies from 1.1.0 on offer as an update.
* Update test: `tools\test_update.ps1` installs the package into a scratch folder, serves a repackaged "9.9.9" from 127.0.0.1
  (`FORMA_UPDATE_FEED`, accepted only for loopback http) and clicks through the update with UI Automation (not in CI).
* Benchmarks: `FORMA.exe --benchmark out.json [--scene key | --atoms N] --size 1920x1080 --scale 2` (results in the test report).
* Docs: `docs/USER_GUIDE.md`, `docs/SHORTCUTS.md` (generated by `tools/make_shortcuts_doc.py` from the action registry),
  `docs/PROJECT_SCHEMA.md`, `docs/THIRD_PARTY_NOTICES.md`, `docs/TEST_REPORT.md`; all are embedded in the app (Help menu) and shipped.

### Automation flags (FORMA.exe)

`--screenshot <png>` (render, save, exit; `--settle-timeout <s>` caps the wait for the scene to settle, default 60), `--scene <sample>`, `--size WxH` (logical), `--scale <f>` (absolute UI scale, ignores the
monitor setting), `--layout single|split|triple|quad`, `--path-traced`, `--select <object name>`, `--backend vulkan|d3d12|opengl|warp|d3d11`,
`--benchmark <json>`, `--atoms N`, `--frames N`, `--navigate` (benchmark as user navigation: draft quality, dynamic resolution),
`--dialog preferences|exportImage|about|shortcuts` (screenshot with a dialog open), `--export <png>` with `--export-size
1080p|1440p|4k|5k|8k|WxH`, `--export-renderer raster|pathtraced`, `--export-samples N` (real image exporter, then exit),
`--gpu-info` (adapters, tier, measurements, CUDA status as JSON), `--gpu <index>` / `FORMA_GPU`,
`--quality auto|ultra|high|medium|low|minimal`, `--calibrate` (measure the GPU, print JSON),
`--check-update` (ask the releases page, print JSON; exit code 1 if the check failed),
`--no-recovery`, positional file. `--apply-update` is internal: the updater starts the new version with it. Automation windows are frameless and forced visible (CTest starts children hidden).

## Open issues

1. The installer's Start Menu / file-association / Settings ▸ Apps steps were not executed on this machine (to leave the user profile
   untouched); extraction, install to a folder, launch and uninstall were verified.
2. Measured on an RTX 5090 and one entry-level AMD integrated GPU (2 RDNA 2 CUs, measured Minimal). Intel integrated GPUs,
   discrete AMD/Intel GPUs and faster integrated GPUs are untested; their tier is measured at first start. Tiers for other
   NVIDIA GPUs come from published core counts and approximate clocks (unit-tested), not from measurements on those cards.
3. There is no AMD/Intel GPU path tracer (the CPU is used). Reading Windows' per-app GPU preference is unit-tested only.
4. A raster export renders each accumulated sample in one GPU submission. Measured GPUs limit the export size so that a sample is
   estimated at about 1 s, which is a heuristic against Windows' 2 s GPU reset, not a guarantee.
5. Updates are not signed. A compromised GitHub account or release could ship a matching ZIP and checksum. 1.0.0 and 1.0.1 have no
   updater and need one manual install of 1.1.0. The self-update was tested against a local fake release, not yet between two
   published releases.

## Next action

None scheduled. Candidates: tiled raster captures (to lift the speed-based export limit on slow GPUs), and measurements on
Intel integrated and AMD discrete GPUs when available.

## Status log

(updated as work proceeds — newest last)

* 2026-12-18 — Environment inspected; Qt 6.12.1 fetched (SHA-1 verified); Boost 1.90 subset built; RDKit/Gemmi built.
* 2026-12-18 — Core, science, IO, jobs, renderer, path tracer and the QML shell implemented; launch scenes match references 01–03.
* 2026-12-18 — Controller integration tests and screenshot smoke tests added (CTest label `gui`); app logic split into `forma_appcore`.
* 2026-12-18 — Deliverable screenshots and reference comparisons; benchmarks (4K and up to 10⁶ atoms); docs written.
* 2026-12-18 — Packaging: portable folder/ZIP and per-user installer; clean-environment launch verified on all backends; WARP software
  fallback added after Qt's Mesa llvmpipe proved to be OpenGL 3.0 only; D3D11 shading defect found and recorded.
* 2026-12-18 — Backend lighting fixed: D3D11 sampled unbound texture slots (one binding set shared by pipelines with different HLSL
  register maps), so each pipeline now binds its own copy. Vulkan/D3D12/WARP lost most shadow-map coverage to a stale scissor
  (viewport set before any pipeline was bound), so the viewport is now re-applied after every pipeline bind. Tube and mesh shadow
  passes got signature-matched pixel shaders. New `tst_backends` compares every backend with D3D12; screenshots, benchmarks
  and the package were regenerated.
* 2026-12-18 — NVIDIA GPU auto-detection and tuning: DXGI + NVML inventory, Ultra/High/Medium/Low tiers and render profiles,
  explicit adapter selection for Vulkan and Direct3D, Preferences ▸ Graphics (quality, dynamic resolution, CUDA switch),
  `--gpu-info` / `--gpu` / `--quality`. Dynamic resolution while navigating, driven by GPU timestamps. CUDA path tracer
  sharing the CPU kernel (13–72× faster than 32 CPU threads on the RTX 5090; CPU/CUDA mean luminance within 0.12 %). Export
  presets to 8K with hardware limits; large PNGs written with lighter compression (2.7× faster); overlay line widths scale with
  image height; denoiser guides fixed at translucent sheets (no more colour halo). New `tst_gpu`; `tst_backends` pins the tier.
* 2026-12-19 — Integrated graphics: DXCore integrated detection and shared-memory budget; adapter choice honours Windows'
  power-saving preference and a new Preferences ▸ Graphics ▸ Graphics processor setting; measured tiers for non-NVIDIA GPUs
  (`GpuCalibration`, `--calibrate`, Measure again) and a Minimal tier. The AMD iGPU measures Minimal on Vulkan, D3D12 and D3D11.
  Volume ray march made 2.3–3.4× faster on Direct3D (no loop unrolling or branch flattening). Conservative depth tried and
  reverted (X8000 on D3D). Failed pipelines are skipped rather than bound (they lost the D3D12 device). Raster captures spread
  their samples over frames (the iGPU was reset by 4K exports, which then crashed), cached GPU resources are released with
  deleteLater, readback failures are reported, and measured GPUs limit raster export size by time. `tst_backends` compares
  the iGPU on three APIs and a 4K iGPU export with the default GPU.
* 2026-12-19 — GitHub repository (private) with Windows CI and releases: `.github/workflows/windows.yml` builds, tests and
  packages every push on a GPU-less `windows-2025` runner and publishes tagged versions as releases; the version comes from
  `CMakeLists.txt` only (executable version resource, packages, installer). CI builds use the CUDA 13.5.1 compiler subset
  from NVIDIA's redistributables (13.1 does not support MSVC 14.52, and its front end crashed) and the Khronos Vulkan headers. Fixed on the way:
  the Basic Render Driver is software, a requested graphics API that is unavailable falls back instead of hanging or
  rendering nothing, `--backend warp` really renders on WARP (it had rendered on the chosen GPU), and screenshot mode
  reports whether the scene settled.
* 2026-12-19 — 1.0.0 released; repository made public. 1.0.1: project files record the version that wrote them (1.0.0
  wrote a fixed "FORMA 1.0.0"; `tst_io` now checks it), `SHA256SUMS.txt` has LF line endings so `sha256sum -c` accepts it,
  release notes name the version, and the installer's closing message fits `-NoIntegration`.
* 2026-12-19 — 1.1.0: MIT license. Self-update: the title bar shows "New update available! <version>"; one click downloads,
  verifies and unpacks the release ZIP with a progress bar, then FORMA closes, the new version replaces the program folder
  (keeping user files, rolling back if it does not start) and restarts with the open document. Help ▸ Check for updates,
  Preferences ▸ Updates (automatic check on by default), `--check-update`, `tst_update` (14 functions with a local HTTP feed) and
  `tools/test_update.ps1` (installed copy updated end to end; `-Rollback` checks the restore). The end-to-end test found that Windows PowerShell's
  `Compress-Archive` stores `\` in ZIP entry names, which Qt's ZIP reader lists as `/` but cannot read back: packages are now
  written with `/`, and the updater reads both. Dialogs scroll when they are taller than the window (Preferences at 1280 × 720).
