# FORMA 1.1.0 test report

Date: 2026-12-18. Build: Release, MSVC 14.50, Qt 6.12.1, RDKit 2026.09.3, Gemmi 0.7.5, CUDA 13.1 (static runtime).
Machine: Windows 11 Home 10.0.26300, AMD Ryzen 9 9950X, NVIDIA GeForce RTX 5090 plus an AMD
Radeon iGPU, 3840 × 2160 display at 150 % scaling. NVIDIA driver 621.47. FORMA detects the RTX 5090 as the
**Ultra** tier, and every measurement below uses that automatic choice unless it says otherwise.
Release packages are built by GitHub Actions (MSVC 14.52, CUDA 13.5.1); see Continuous integration.
Version 1.0.1 changes only packaging and the version recorded in project files. Version 1.1.0 adds
the self-update and the MIT license; rendering, science and performance code are unchanged, so the
measurements below, made with 1.0.0, still apply. All test suites, the packaging launch check and
the update tests were run again with 1.1.0 on 2026-12-19 (see Self-update).

Reproduce everything below with:

```powershell
powershell -File tools\build.ps1 -Preset release
powershell -File tools\test.ps1                  # or: ctest --test-dir build\release
powershell -File tools\make_screenshots.ps1      # screenshots and reference comparisons
powershell -File tools\package.ps1               # packages and clean-environment launch check
powershell -File tools\test_update.ps1           # self-update of an installed copy (add -Rollback for the restore)
```

## Summary

| Area | Result |
|---|---|
| Unit and integration tests | **106 test functions in 8 suites plus 15 cross-backend and cross-GPU image comparisons: all pass** (`ctest`: 12/12 tests, including 3 GUI smoke runs) |
| Scientific validation | All checks against independent references pass (see below) |
| Performance | Targets met at the Ultra tier: default scenes 312–846 fps in a 4K window (target 60); 97,336 atoms at 163 fps (target 30) |
| GPU detection and tuning | RTX 5090 detected through DXGI and NVML and classified Ultra; the integrated AMD GPU detected as integrated and measured Minimal on Vulkan, Direct3D 12 and Direct3D 11; adapter selection verified for both GPUs; 19 classification cases for other NVIDIA GPUs pass |
| CUDA path tracer | 13–72× faster than the CPU tracer on 32 threads; same image as the CPU within 0.1 % mean luminance; no CUDA DLL or toolkit needed at run time |
| Resolutions | Windows from 1280 × 720 to 3840 × 2160 at 100–300 % (up to 7680 × 4320 pixels) render correctly; exports up to 16384 × 9216 (raster) and 8K path traced verified |
| Screenshots | 15 live captures, including 1586 × 992 at 100 %, 3840 × 2160, 1280 × 800 and 150 %; 6 side-by-side comparisons with the references |
| Packaging | Portable ZIP and per-user installer built. The staged app starts and renders with only System32 on PATH, on Vulkan, Direct3D 12, Direct3D 11, OpenGL and WARP |
| Rendering consistency | All five graphics backends render the same image (see Rendering consistency across backends) |
| Self-update | An installed 1.1.0 found a newer release on a local test server, showed **New update available!**, downloaded and verified it with a progress bar, replaced its program folder, kept the user's files and restarted itself. A release that cannot start was rolled back to 1.1.0. The check against the real releases page works from a clean environment |
| Continuous integration | Every push to `master` is built, tested and packaged on a GitHub-hosted Windows Server 2025 runner without a GPU; all suites pass there (hardware-specific cases skip). The package built there runs on the RTX 5090 with the CUDA path tracer |
| Open defects | None known. Two backend-specific lighting defects were found and fixed (same section); the first CI runs found four more, all fixed (see Continuous integration) |

## Automated tests

Reports are written to `build/release/test-reports/` as text and JUnit XML. Counts exclude QtTest's per-suite setup and teardown.

| Suite | Tests | What it covers |
|---|---|---|
| `tst_crystal` | 15 | Diamond conventional cell, d(111) = a/√3, (000) rejected, 5×5×5 = 1000 sites, launch-scene counts, CIF silicon, NaCl stoichiometry, plane move/clip keeps coordinates, vacancy + undo, substitution, triclinic metrics against Gemmi, direct vs minimum-image distance, cell edits invalidate symmetry, section polygon, crop to particle |
| `tst_chemistry` | 12 | Ethanol from SDF, bonds inferred from XYZ, degenerate measurements, conformer scene, torsion set to 38.2°, torsion apply/revert/undo/redo/save/reopen, ring torsion blocked, constraint solving and conflicts, validation, hydrogens remove/add, RDKit services, MMFF relaxation |
| `tst_orbital` | 11 | 3d xy sign and symmetry, normalisation, ⟨r⟩, radial nodes of 3p/4s, p z nodes, d xy nodal planes, orthogonality, reproducible sampling, isosurface lobes, Cube round trip, Slater Z_eff and nucleus composition |
| `tst_io` | 10 | XYZ, SDF (charge, isotope, bonds), PDB crambin, CIF round trips; malformed inputs fail cleanly; project round trip for every sample; atomic save; archive safety (traversal, symlinks, zip bomb); schema 0 → 1 migration; GLB export |
| `tst_jobs` | 3 | Background jobs complete, cancel, and report failure |
| `tst_app` | 22 | Drives the real `AppController`: launch-scene status and plane facts; plane edits (one undo step each); slider previews are not history; (000) rejected; supercell pending apply; torsion apply/revert/one undo step; Apply/Revert/Stay guard; atom delete → vacancy → undo; element substitution; distance measurement; orbital state change and invalid isovalue; drill-down and back with selection kept; .forma save/reload; CIF/XYZ/PDB/SDF/GLB/Cube export; image sizes beyond the hardware limit are refused (raster and path traced); SMILES job; relax job is one undo step; layouts and the action registry; every sample saves and reloads identically; the Graphics processor setting; measuring the integrated GPU (measured tier applied, cached per backend, raster exports limited by time) |
| `tst_gpu` | 19 (43 cases) | NVIDIA tier classification for 19 GPUs and synthetic cases (RTX 50/40/30/20 series, GTX 1080 Ti, laptop derating, memory floors, pre-Turing cap, no NVML); other vendors and software rasterizers; tier names; render profiles never get cheaper at a higher tier, and High equals the built-in defaults; export and capture memory limits; adapter matching by PCI id and by OpenGL renderer string; detection on this machine; integrated GPUs (memory budget from shared memory), the Windows per-app GPU preference, adapter choice (command line, setting, Windows, automatic); calibration budgets, tier decision, cache round trip and tampering, the export time limit, and a measurement of each GPU in this machine; Windows' Basic Render Driver is classified as software; CUDA device probe; CUDA versus CPU path tracer on three scenes, with and without the denoiser (mean luminance within 0.5 %). CUDA cases are skipped on machines without an NVIDIA GPU |
| `tst_update` | 14 | Checksum file parsing and version comparison; the test feed is accepted only on this computer; against a local HTTP feed: newer release found, up to date, failed check (status shown); download, SHA-256 check and unpacking with progress; a damaged download is refused and deleted; a developer build (no file list next to it) does not replace itself; archive entries that are absolute, on a drive or climb out with `..` are refused; `\` entry names (Windows PowerShell 5.1) unpack; the program folder is replaced with user files and the uninstall script kept; a folder in use is left alone; installing into a folder without FORMA, over the package's own folder or from a package without its file list is refused |
| `tst_backends` | 15 | Renders the silicon and orbital scenes with the real `FORMA.exe` on Direct3D 11, Vulkan, OpenGL and WARP, and on the integrated GPU (if there is one) with Vulkan, Direct3D 12 and Direct3D 11, and compares each image with Direct3D 12 on the default GPU: fewer than 0.75 % of viewport pixels may differ by more than 16 grey levels, and mean luminance must agree within 5 %. Every run uses `--quality high`, so all adapters render with the same profile. A 4K export with 16 samples on the integrated GPU is compared with the default GPU's at Minimal. A backend that is not available is skipped: FORMA reports the fallback at startup, and the test stops that run there. The WARP renders must come from the Basic Render Driver, not the GPU. About 100 s |
| `smoke_silicon`, `smoke_conformer`, `smoke_orbital` | 3 | Start `FORMA.exe` in screenshot mode for each launch scene and require a clean exit, a plausible PNG, no QML warnings, and a scene that settled within 180 s (`--settle-timeout`; FORMA reports whether it settled or was captured at the limit). Each takes about 4 s here, and up to about a minute for the orbital scene on the CI runner's software rasterizer (51 s here on WARP limited to 2 cores) |

## Scientific validation

Reference values come from `tools/make_reference_values.py`, which uses Gemmi-python, RDKit and
NumPy (`tests/data/reference_values.json`), never FORMA's own code.

| Quantity | Expected | FORMA |
|---|---|---|
| Si d(111), a = 5.4310 Å | a/√3 = 3.1356 Å | 3.1356 Å (inspector and test, ±1e-4) |
| (111) section through one cell | √3/2 · a² = 25.544 Å² | 25.544 Å² |
| Si 4×4×4 supercell | 512 atoms, 1,024 bonds, Fd-3m (227) | 512, 1,024, Fd-3m (227) |
| Si–Si bond | a√3/4 = 2.3517 Å | 2.3517 Å (±1e-4) |
| NaCl 5×5×5, a = 5.6402 Å | Na₅₀₀Cl₅₀₀, Fm-3m (225) | Na₅₀₀Cl₅₀₀, Fm-3m (225) |
| Triclinic cell (5, 6, 7 Å; 80, 95, 110°) | Gemmi volume, d-spacings, plane normals, minimum-image distance 2.4101 Å | Match (test tolerance 1e-6 to 1e-9) |
| Hydrogen 3d xy | 2 nodal planes, 0 radial nodes, E = −13.6057/9 eV | Match |
| Hydrogen 3p z | 1 nodal plane (z = 0), 1 radial node at r = 6 a₀ | Match |
| Orbital normalisation and orthogonality | ∫\|ψ\|² = 1, ⟨ψᵢ\|ψⱼ⟩ = 0 | Within numerical tolerance |
| Biaryl torsion (conformer sample) | Reported on the acute branch | 30.5°, set to 38.2° and back exactly |

## Performance

`FORMA.exe --benchmark <json>` orbits the camera for the stated number of frames with vsync off.
It then renders 20 full 3840 × 2160 offscreen frames (including GPU readback) and times 500 random
picks. Window: 1920 × 1080 logical at 200 %, so the viewport is 2630 × 1890 device pixels and the
whole window is 3840 × 2160. Backend: Vulkan on the RTX 5090 at the automatic Ultra tier (8× MSAA,
4096² shadow map, 24 SSAO samples). GPU time is measured with GPU timestamps. Raw JSON is in
`build/bench/ultra/`.

| Scene | Atoms | Bonds | Interactive fps (mean) | p95 frame | GPU time | 4K offscreen frame | Pick p95 | Peak memory |
|---|---|---|---|---|---|---|---|---|
| Silicon study | 512 | 1,024 | 712 | 2.7 ms | 0.66 ms | 15.9 ms | 0.005 ms | 626 MB |
| Conformer study | 32 | 33 | 831 | 2.6 ms | 0.42 ms | 15.4 ms | 0.001 ms | 627 MB |
| Orbital study (volumetric) | 1 | 0 | 312 | 6.3 ms | 2.47 ms | 26.6 ms | 0.004 ms | 732 MB |
| Sodium chloride 5×5×5 | 1,000 | 3,000 | 468 | 4.1 ms | 1.37 ms | 19.2 ms | 0.002 ms | 624 MB |
| Crambin (ribbon) | 327 | 337 | 846 | 2.4 ms | 0.39 ms | 15.3 ms | 0.005 ms | 624 MB |
| Silicon 23×23×23 | 97,336 | 194,672 | 163 | 12.2 ms | 5.58 ms | 38.8 ms | 0.604 ms | 809 MB |
| Silicon 50×50×50 | 1,000,000 | 2,000,000 | 26 | 83.9 ms | 39.9 ms | 232 ms | 6.4 ms | 1,754 MB |

Startup to first frame: 0.9–1.1 s for the sample scenes, 3.4 s for one million atoms. Compared with
the earlier run at the standard (High) settings, the frame rates are within run-to-run variation,
except the orbital scene, which ray-marches 320 instead of 200 steps per ray at Ultra (372 → 312 fps).
At these frame rates the small scenes are limited by the CPU and presentation, not the GPU: the
GPU is busy for less than 1 ms of each silicon frame. Peak working set is 40–50 MB higher than
in the earlier run.

## GPU detection and quality tiers

`FORMA.exe --gpu-info` on this machine:

| Adapter | Detected | Tier |
|---|---|---|
| NVIDIA GeForce RTX 5090 | Blackwell, compute capability 12.0, 21,760 CUDA cores, 3,090 MHz maximum clock, 134 TFLOPS FP32, 31.8 GB | **Ultra** (preferred) |
| AMD Radeon(TM) Graphics | integrated (DXCore), 2 GB carve-out, rendering budget 62.8 GB of shared system memory, driver 32.0.21030.2001 | **Minimal** (measured) |
| Microsoft Basic Render Driver | software | Minimal |

* **Adapter selection**: with `QT_LOGGING_RULES=qt.rhi.general=true`, the default Vulkan and Direct3D 12 runs create their device
  on the RTX 5090, and `--gpu 1` makes both create it on the AMD iGPU. Screenshots from both GPUs render correctly.
* **Profiles**: Ultra raises MSAA to 8×, the shadow map to 4096² (penumbra width is unchanged, because the filter
  radius is defined at 2048²), SSAO to 24 samples, accumulation to 64 frames, volume steps to 160/320/512, orbital grids
  to 320³ (view) and 448³ (stills) and path-tracer bounces to 6. The tier can be changed in Preferences ▸ Graphics, where
  the change applies immediately.
* **Classification** (`tst_gpu`): RTX 5090, 5080 and 4090 → Ultra; RTX 4070 and 3080 → High; RTX 3070 Ti, 4060, 3060 and
  GTX 1080 Ti → Medium; RTX 2060 → Low. A laptop RTX 5090 is High (the same chip at desktop clocks would be Ultra). A fast GPU
  with 8, 6 or 4 GB drops to High, Medium or Low. A fast Pascal GPU is capped at Medium. These cases use published core
  counts with approximate maximum clocks; only the RTX 5090 was measured.

## Integrated graphics

Measured on the same machine's AMD Radeon(TM) Graphics (2 RDNA 2 compute units, 2 GB carve-out),
selected with `--gpu 1`. The RTX 5090 drives the display.

* **Detection**: DXCore marks the AMD GPU integrated and the RTX 5090 discrete (D3D12's UMA flag is
  the fallback). Windows' power-saving order lists the AMD GPU first. The per-app setting is "Let
  Windows decide", so FORMA chooses the RTX 5090 automatically. Reading the Windows per-app GPU
  preference is unit-tested only: the registry value was not changed on this machine.
* **Measured tiers** (`--calibrate`; reference frames at 1920 × 1080, GPU timestamps; ms per
  frame, silicon / orbital):

| GPU | API | Minimal | Low (budget 16.7 ms) | Result |
|---|---|---|---|---|
| AMD integrated | Vulkan | 12.9 / 40.1 | 15.0 / 61.9 | Minimal |
| AMD integrated | Direct3D 12 | 13.2 / 37.8 | 15.0 / 57.1 | Minimal |
| AMD integrated | Direct3D 11 | 12.9 / 37.0 | 14.4 / 44.4 | Minimal |
| RTX 5090 | Vulkan, Direct3D 12 | 0.4 / 0.5 | 0.5 / 0.6 | Ultra (orbital 1.1 ms at Ultra) |

  A measurement takes 1.5–1.6 s on the integrated GPU. Vulkan reports GPU time two frames late,
  so only the later frames of each scene are used. Without that, the orbital came out at 13 ms
  instead of 40 ms. OpenGL renders on the RTX 5090 whatever adapter is requested, so FORMA
  refuses to measure the AMD GPU with OpenGL and warns in Preferences.
* **Rendering**: `tst_backends` compares the integrated GPU on Vulkan, Direct3D 12 and Direct3D 11
  with the RTX 5090's Direct3D 12 image at the same tier (High). The silicon and orbital scenes
  differ by more than 16 levels in at most 0.12 % of viewport pixels, and the log confirms which
  GPU rendered each image.
* **Viewport frame time** (GPU time, 1920 × 1080 window, Vulkan, at rest):

| Scene | Low, before | Minimal (automatic) | Minimal, navigating (average render scale) |
|---|---|---|---|
| Silicon study | 10.6 ms | 9.15 ms | 9.38 ms (100 %) |
| Orbital study | 46.1 ms | 30.5 ms | 16.2 ms (90 %) |
| Conformer study | | 5.07 ms | 5.08 ms (100 %) |
| Sodium chloride | | 22.1 ms | 17.3 ms (85 %) |
| Crambin | | 4.93 ms | |

  At the previous automatic choice (High, "not tuned") the orbital took 72.5 ms per frame.
* **Direct3D volume rendering**: the orbital ray march ran 2.2–3.4× slower on Direct3D than on
  Vulkan, because the HLSL compiler unrolled the march loop and flattened its gradient branch.
  The loop and branch now carry `[[dont_unroll]]` / `[[dont_flatten]]` (HLSL `[loop]` / `[branch]`)
  and the shell constants no longer live in an indexed array. Integrated GPU, Direct3D 12: Minimal
  87.7 → 37.8 ms, Low 140 → 57.6 ms; Direct3D 11 Low 135 → 44 ms. RTX 5090, Direct3D 12 Ultra:
  3.84 → 1.12 ms. Images are unchanged (`tst_backends`).
* **Conservative depth** (`layout(depth_greater)` for the sphere impostors) was tried: 9 % faster
  on the sodium chloride scene (22.1 → 20.1 ms). The Direct3D compiler rejects it together with
  MSAA position input (error X8000), and the failed pipeline lost the Direct3D 12 device, so it
  was reverted. Pipelines that fail to compile are now skipped instead of bound, and a
  measurement that hits one is reported as failed rather than saved.
* **Exports** (orbital, Vulkan, Minimal): a raster export rendered all its samples in one GPU
  submission. On the integrated GPU, 4K with 16 samples kept the GPU busy for about 4 s. Windows
  reset it, the readback failed (`VK_ERROR_MEMORY_MAP_FAILED`) and FORMA crashed. Captures now
  spread their samples over frames, about 150 ms of GPU work per frame, and the cached orbital
  volume and scene buffers are released only after the frame that used them. Results after the
  change:

| Export (integrated GPU) | Before | After |
|---|---|---|
| 4K, 4 samples | 1.96 s | |
| 4K, 16 samples | crash (GPU reset) | 5.7 s |
| 4K, 64 samples | crash (GPU reset) | 20.7 s |
| 8K, 64 samples | hung | 88.7 s (one sample ≈ 1.3 s); now refused, see below |

  At the same tier (High), the integrated GPU's 4K export matches the RTX 5090's: no pixel differs
  by more than 18 levels. On the RTX 5090 export times are unchanged: 1080p 0.57 s, 4K 0.88 s,
  8K 3.44 s, 16384 × 9216 with 16 samples 14.4 s. Because one sample is still one submission,
  raster exports on measured GPUs are limited to sizes whose sample is estimated at about 1 s
  (2.1× the measured interactive frame per 1080p). The integrated GPU at Minimal: 24 megapixels
  (5K yes, 8K no). The Export dialog explains the limit and points to the path tracer, which
  runs on the RTX 5090 here.
* **Preferences** on the integrated GPU show "integrated", the shared-memory budget, the DXGI
  driver version, the measured reason ("Measured: Minimal renders the reference scenes in 40.1 ms
  per 1080p frame; Low would need 61.9 ms") and **Measure again**. A note appears when `--gpu` or
  `FORMA_GPU` overrides the **Graphics processor** setting.

## CUDA path tracer

The CPU and CUDA path tracers compile the same kernel source (`src/render/PtKernel.h`). Each pixel
and pass seeds its own random stream, so both devices trace the same paths. `bench_pathtracer`,
1586 × 992 pixels, 64 samples per pixel, 3 bounces, adaptive sampling and denoising off:

| Scene | CPU, 32 threads | CUDA, RTX 5090 | Speed-up | Mean luminance, CUDA vs CPU |
|---|---|---|---|---|
| Silicon study | 70.5 ms/spp | 5.35 ms/spp | 13× | −0.097 % |
| Conformer study | 17.1 ms/spp | 0.37 ms/spp | 46× | +0.002 % |
| Orbital study (volume) | 212 ms/spp | 2.93 ms/spp | 72× | −0.001 % |
| Sodium chloride | 67.0 ms/spp | 3.55 ms/spp | 19× | +0.003 % |
| Crambin | 24.4 ms/spp | 1.57 ms/spp | 16× | 0.000 % |

* The first CUDA scene includes about 90 ms of one-time context creation. Later scenes set up in 2–8 ms.
* Precision: the CUDA build uses IEEE square roots, faster division for shading, exact division in
  ray–primitive intersection and a fast exponential only for volume absorption. Full `--use_fast_math`
  was 26 % faster on silicon but shifted its mean luminance by 0.85 % and produced NaN pixels, so it
  is not used.
* Long passes are split into launches of about 25 ms, so the display driver's 2-second timeout is
  never reached, the desktop stays responsive and cancelling takes effect quickly.
* The viewport's path-traced preview runs on CUDA: silicon at 2379 × 1488 (the viewport at 150 %)
  reaches 213–224 of 256 samples within the 3.7 s screenshot window.
* **Denoiser fix**: the à-trous denoiser's guide images used to come from the first random sample.
  Inside a 35 %-opaque section sheet, pixels whose first sample passed through it looked like
  background to the filter, which smeared sheet colour into a halo around the sheet. The guides
  now come from one deterministic ray per pixel: normal and depth from the surface behind the
  sheet, and albedo blended by the sheet's opacity. The halo is gone and the lattice behind the
  sheet stays sharp (`build/gpu_sel/pt_cmp.png`).

## Dynamic resolution and navigation

`--benchmark --navigate` treats the orbit as user navigation, so the draft quality and dynamic
resolution are active. Window 4K (3235 × 2025 viewport), Ultra tier:

| Scene | Mean frame interval | GPU time | Render scale |
|---|---|---|---|
| Silicon study | 1.70 ms | 0.85 ms | 100 % throughout (no reduction needed) |
| Silicon, 1,000,000 atoms | 40.2 ms (p95 81 ms) | 41.9 ms | Lowest 72 %, settled at 85 % |

The million-atom scene is limited by vertex work, not pixels. When the step from 85 % to 72 % gained
less than 10 %, FORMA went back to 85 % and stopped lowering the scale, so sharpness isn't traded
away for no speed. At rest the viewport always renders at full resolution.

## Resolutions, scaling and exports

* **Window sizes and display scales**: silicon screenshots at 1280 × 720, 1366 × 768 and 1920 × 1080 at 100 %;
  1920 × 1080 at 125 %, 200 % and 300 %; 1600 × 900 at 150 %; 2560 × 1440 at 200 %; 1280 × 720 at 300 %; and
  3840 × 2160 at 200 % (a 7680 × 4320 surface). All exit cleanly in 3.6–11 s with a correctly rendered viewport.
  At 1280 × 720 the scene tree was cramped by the saved-views panel, so the scene tree now keeps at least
  45 % of the left dock on short windows.
* **Line widths**: GPU overlay lines (cell edges, plane outlines, measurements) were a fixed number of pixels, so they
  became hairlines on high-DPI displays and in 8K exports. Their width and dash pattern now scale with image height
  (above 1000 px), in the same way as labels and the path tracer's overlay pass.
* **Exports** (`FORMA.exe --export`, the same code as the Export dialog):

| Export | Time | Notes |
|---|---|---|
| 1080p raster, 64 samples | 0.63 s | |
| 4K raster, 64 samples | 0.88 s | 2.3 s before the PNG compression change |
| 8K raster, 64 samples | 3.5 s | 9.3 s before; 8× MSAA kept (fits the memory budget) |
| 16384 × 9216 raster, 16 samples | 14.5 s | 39 s before; MSAA lowered to 2× to fit the 45 % video-memory budget |
| 4K path traced (CUDA), 256 samples | 6.9 s | |
| 8K path traced (CUDA), 256 samples | 25.5 s | PNG metadata records "CUDA · NVIDIA GeForce RTX 5090, 256 samples per pixel, 6 bounces" |
| 8K path traced orbital (CUDA), 128 samples | 12.1 s | |

  Large PNGs (8 megapixels and up) are written with lighter zlib compression: 2.7× faster, files about 15 % larger.
  The Export dialog shows this machine's limits: 16384 px per side and 226 megapixels for raster exports.
  Larger sizes are not offered, and `tst_app` checks that they are refused.

## Screenshots and comparison with the approved designs

All images are live captures of `FORMA.exe` (`--screenshot`). Reference pixels appear only in
the comparison sheets in `docs/screenshots/compare/`, never in the application. The captures and
their sizes are listed in `docs/screenshots/capture-log.txt`.

| Capture | Size |
|---|---|
| `01-silicon_1586x992_100pct.png` … `06-hydrogen-3pz_1586x992_100pct.png` | 1586 × 992 at 100 % |
| `silicon_3840x2160_200pct.png` | 3840 × 2160 (4K at 200 %) |
| `silicon_1280x800_100pct.png`, `conformer_…`, `orbital_…` | 1280 × 800 at 100 % |
| `silicon_1586x992_150pct.png` | 2379 × 1488 (150 %) |
| `silicon_quad_1586x992.png` | Four viewports (perspective, top, front, right) |
| `orbital_pathtraced_1586x992.png` | CPU path-traced preview, badge "Path traced (CPU) · N / 256 spp" |
| `nucleus_1586x992.png`, `crambin_1586x992.png` | Nucleus schematic with quark inset; protein ribbon |

**References 01–03 (approved).** Shell layout, dock widths, tree structure, saved views with
thumbnails, inspector sections, field layout, colour tokens and status bar match the designs.
These differences are deliberate, because FORMA shows computed values where the mock-ups contain
inconsistent or invented ones:

* 01: the reference status bar says "Cell: 5 × 5 × 5" next to 512 atoms. 512 atoms is a 4 × 4 × 4
  diamond supercell (5 × 5 × 5 would be 1,000), so FORMA shows 4 × 4 × 4. The reference area
  "32.021 Å²" is not derivable from the scene; FORMA shows the computed section area, 25.544 Å².
* 02: the reference shows an invented 49-atom "organic framework". FORMA uses a real, RDKit-embedded
  molecule (32 atoms, 33 bonds) with the same kind of biaryl torsion. Its angle (30.5°) and bond
  lengths are measured from the geometry.
* 03: the lobe shapes are the true |ψ|² isosurfaces of 3d xy rather than the reference's stylised
  petals. Phase colours, nodal planes and the inspector match.

**References 04–06 (secondary).** 04: the reference status says "Atoms: 750 (Cl⁻ 500, Na⁺ 250)",
which breaks NaCl stoichiometry. FORMA shows Na₅₀₀Cl₅₀₀ (1,000 atoms in a 5 × 5 × 5 cell). 05 and 06
were used for interaction and layout ideas (bond editor, density cloud). FORMA keeps the shell of
01–03, as the brief requires.

## Rendering consistency across backends

Two backend-specific defects made the lighting depend on the graphics API. Neither produced an
error, a warning or a debug-layer message; both were found by comparing images between backends.

1. **Direct3D 11: atoms and bonds nearly black.** The main-pass pipelines (background, ground,
   spheres, tubes, meshes, volume) shared one shader-resource-binding set, but their shaders put
   the same textures in different HLSL registers (the sphere shader has the AO texture in t0, the
   ground shader has the shadow map in t0, the background samples nothing). When the same set
   stayed bound across a pipeline change and only dynamic offsets changed, Qt's D3D11 backend did
   not rebind the texture slots. The spheres, tubes and meshes then read zero from the shadow map
   and the AO texture: fully shadowed and fully occluded. Fix: each pipeline binds its own copy of
   the shared set (`src/render/Renderer.cpp`, `srbFor`).
2. **Vulkan, Direct3D 12 and WARP: bonds cast no shadows.** The shadow and depth prepasses set
   their viewport straight after `beginPass()`, before any pipeline was bound. These backends set
   the scissor rectangle to match the viewport only while a pipeline is bound, so a stale scissor
   clipped most of the 2048 × 2048 shadow map. D3D11 and OpenGL do not scissor such pipelines, so
   they were correct. Fix: the pass viewport is re-applied after every pipeline bind (`usePipeline`).

A third, latent issue was fixed at the same time. The tube and mesh shadow passes used a pixel
shader whose input signature did not match their vertex shaders. The D3D11 debug layer reported
this as a linkage error on every instanced shadow draw (199 times in one screenshot run), and it
now reports nothing. Those
passes now use `tube_shadow.frag` and `mesh_shadow.frag`.

Mean absolute difference from Direct3D 12 over the viewport, in 8-bit grey levels (silicon scene,
1280 × 800). Eight further scenes and modes (conformer, orbital, salt, hydrogen 3pz, crambin,
nucleus, quad layout, path-traced preview) give the same mean luminance on Vulkan, D3D11 and
D3D12, and differ from each other by at most 0.35 grey levels:

| Backend | Before the fixes | After |
|---|---|---|
| Direct3D 11 | 20.9 (luminance −30 %) | 0.00 |
| Vulkan | 0.44 (shared the D3D12 shadow defect) | 0.42 |
| WARP | 0.28 (shared the D3D12 shadow defect) | 0.06 |
| OpenGL 3.3 | 2.88 (the only backend with correct shadows) | 1.31 (MSAA and precision) |

`tst_backends` fails on the code from before the fixes: D3D11 differs in 24.6 % of viewport
pixels, and OpenGL in 3.0 % (that is, against a reference that was itself missing shadows).

**Correction (2026-12-19).** From the introduction of explicit adapter selection (NVIDIA GPU
detection, 2026-12-18) until 2026-12-19, `--backend warp` rendered on the GPU FORMA had chosen:
FORMA set `QT_D3D_ADAPTER_INDEX` for that GPU, and Qt ignores its prefer-software flag when an
adapter index is set. WARP results recorded in that period may therefore show the RTX 5090. This
was fixed, and `tst_backends` now fails if a WARP render does not come from the Basic Render Driver.
Measured since the fix, WARP renders the silicon and orbital scenes identically to Direct3D 12 on
the RTX 5090 at the same profile (0.00 % of viewport pixels differ).

## Self-update

Measured 2026-12-19 with the 1.1.0 package built here.

**Against the real releases page.** The packaging launch check runs the staged `FORMA.exe
--check-update` with PATH reduced to System32. It reached github.com over TLS (Qt's Schannel
backend, the only TLS plugin shipped) and reported `upToDate, newest release 1.0.1 (this is 1.1.0)`.
No account or token is involved: the check reads the public `SHA256SUMS.txt` of the newest release.

**End to end** (`tools/test_update.ps1`, about 35 s). The script installs the 1.1.0 setup into a
scratch folder (without Start menu, file association or Settings ▸ Apps entry), adds a file of
the user's to the program folder, and serves a fake release 9.9.9 (the same build repackaged with
a marker file) from 127.0.0.1 at 3 MB/s. It then starts the installed FORMA and clicks the title
bar notice through UI Automation:

| Step | Observed |
|---|---|
| Notice | "New update available! 9.9.9" in the title bar after the first check (8 s after start) |
| Download | Title bar "Updating to 9.9.9… 31 %"; update window "Downloading FORMA 9.9.9… 8.5 of 27.4 MB" with its progress bar |
| Verify and unpack | SHA-256 matched the release's `SHA256SUMS.txt`; package unpacked into `%LOCALAPPDATA%\FORMA\FORMA\updates\9.9.9` |
| Install | FORMA closed (exit code 0); the new version replaced the program folder in about 1 s |
| Restart | The updated FORMA started by itself and showed "FORMA was updated from 1.1.0 to …" (the run had no saved document open, so reopening one was not exercised) |
| Result | Marker file present, the user's file and `uninstall.ps1` kept, previous folder removed, no `.new-update`/`.old-update`/`.failed-update` left; `update.log`: "FORMA 9.9.9 started; previous version removed" |

The toast in that run reads "updated from 1.1.0 to 1.1.0", because the fake 9.9.9 package contains
the 1.1.0 executable and FORMA names the version it was built as.

**Rollback** (`tools/test_update.ps1 -Rollback`). The fake 9.9.9 lacks its QtQuick.Layouts module,
so its installer part (which uses no QML) runs but the application cannot start. Observed: the new
version exited with code 2, the installer restored 1.1.0, said "FORMA 9.9.9 did not start on this
computer, so FORMA 1.1.0 was restored.", and started 1.1.0 again; the user's file was kept and no
update folders were left. `update.log`: "FORMA 9.9.9 did not start (exit code 0x2); restoring 1.1.0",
"FORMA 1.1.0 restored".

The first end-to-end run failed at unpacking: Windows PowerShell 5.1's `Compress-Archive` stores
`\` in ZIP entry names, which Qt's ZIP reader lists with `/` but cannot read back. Packages are now
written with `/` (`tools/ziputil.ps1`), and the updater also reads `\` names (unit-tested).

Not tested: an update between two published GitHub releases (possible once 1.1.0 and a later
version are published); reopening a saved document after the restart; and a program folder the
user cannot write to (FORMA then refuses before downloading and links to the release page).

## Packaging and clean-environment launch

`tools/package.ps1` produced (SHA-256 in `dist/SHA256SUMS.txt`):

* `dist/FORMA-1.0.0-win64/`: 314 files, 71 MB, app-local MSVC runtime, no debug or import files
  (1.1.0: 317 files, 72 MB; adds Qt Network, its Schannel TLS plugin, `LICENSE.txt` and the
  `forma-files.txt` file list the updater uses)
* `dist/FORMA-1.0.0-win64-portable.zip` (27 MB)
* `dist/FORMA-1.0.0-win64-setup.exe` (27 MB; IExpress self-extractor with a per-user install script;
  not code-signed)

The CUDA path tracer is linked into `FORMA.exe` (the executable grew from 7.6 MB to 11.4 MB). `dumpbin /dependents`
lists no CUDA or NVML DLL, and the package contains none: the CUDA driver and NVML are loaded from the NVIDIA display
driver at run time. Started from the staged folder with PATH reduced to System32, `FORMA.exe --gpu-info` reports CUDA
available on the RTX 5090, and a path-traced screenshot renders on CUDA. The CUDA Toolkit EULA is in `licenses/`.

Launch check: the staged `FORMA.exe` was started from `%TEMP%` with PATH reduced to System32, no Qt
variables set, and a forced graphics backend. Viewport luminance was measured from each capture:

| Backend | Result | Viewport luminance |
|---|---|---|
| Vulkan (default) | Starts and renders | 90.9 |
| Direct3D 12 | Starts and renders | 90.9 |
| Direct3D 11 | Starts and renders | 90.8 |
| OpenGL 3.3 | Starts and renders | 90.1 |
| Direct3D 12 on WARP (software) | Starts and renders | 88.6 |

Measured 2026-12-19 with 1.0.1, and again with 1.1.0 (same values). WARP is reported as a software device, so it renders at the Minimal profile
(no MSAA, lighter ambient occlusion), which makes the viewport slightly darker; the earlier value
of 90.9 was most likely measured on the GPU (see the correction above). Before the lighting fixes,
the values were 93.6 / 93.7 / 61.5 / 90.2 / 94.0. Vulkan, D3D12 and WARP were brighter then
because most of their shadows were missing. The launch check now also fails if a backend's
viewport is one flat colour, or if the scene did not settle.

Installer: the setup EXE was extracted (`/C /T:`), and `install.ps1` installed the payload into a
scratch folder (the package plus `uninstall.ps1`). The installed `FORMA.exe` started and rendered from a clean
environment, and `uninstall.ps1` removed the folder. The Start Menu shortcut, the `.forma`
association and the Settings ▸ Apps entry were **not** exercised, to avoid changing this
machine's user profile. Those steps are plain registry and shortcut writes in
`packaging/install.ps1`.

## Continuous integration

`.github/workflows/windows.yml` runs on every push to `master` and every pull request, on a
GitHub-hosted `windows-2025` runner (Windows Server 2025, Visual Studio 2026 with MSVC 14.52,
CMake 4.5). It builds FORMA with the CUDA path tracer, runs all CTest suites, packages the
portable ZIP and installer with the clean-environment launch check, and uploads them. A tag
`vX.Y.Z` that matches the project version also publishes them as a GitHub release.

The runner has no GPU: Windows renders through the Microsoft Basic Render Driver (WARP). There,
in run 50474196633, all 11 CTest tests passed. These cases skip because the hardware is
missing: Vulkan and OpenGL parity (no Vulkan driver, and OpenGL 3.0 only), the integrated-GPU
comparisons and measurement, and the CUDA cases. The launch check passed on the automatic choice,
Direct3D 11, Direct3D 12 and WARP (settled after 8–16 s; viewport luminance 88.6–88.8).

The portable ZIP built in that run was unpacked here and started with PATH reduced to System32.
It reports version 1.0.0, CUDA compiled in and available (runtime 13.5), renders with Vulkan on
the RTX 5090, and made a path-traced 1920 × 1080 export with 128 samples per pixel on CUDA in 1.4 s.

Timing: the first run downloaded Qt and built zlib, Boost, Gemmi and RDKit in about 45 minutes.
These are cached, and later runs take about 21 minutes (build 7 minutes, GUI tests on WARP 12 minutes).

The first runs found and fixed:

1. CUDA 13.1 does not support MSVC 14.52 (`cudafe++` crashed while CMake identified the CUDA
   compiler); the build now uses CUDA 13.5.1, which supports MSVC 19.20–19.59.
2. Qt declares its Vulkan classes only where the Vulkan headers are present at build time;
   machines without the Vulkan SDK now get the Khronos headers (`tools/bootstrap_vulkan_headers.ps1`).
3. Windows' Basic Render Driver, used when no GPU driver is installed, was classified as an
   integrated GPU and measured for 34 s; it is now recognized as software.
4. An explicitly requested graphics API that the machine could not provide left FORMA without a
   renderer (Vulkan) or with an empty viewport (OpenGL 3.0); FORMA now falls back. While checking
   this, `--backend warp` turned out to render on the GPU (see the correction above).

## Open issues

1. **Qt's bundled Mesa llvmpipe (`opengl32sw.dll`, Mesa 11.2.2)** only provides OpenGL 3.0, which
   can't run FORMA's instanced pipelines. FORMA's software fallback is therefore D3D12 on WARP, and
   the Mesa DLL is not shipped. A request for OpenGL on such a machine falls back to another API.
2. **CI covers the software path only.** Vulkan, OpenGL, CUDA and integrated-GPU rendering are
   tested on this machine, not on the GPU-less CI runner. Release binaries are not code-signed.
   The end-to-end update test opens a window and runs here, not in CI.
3. Integrated graphics was measured on one entry-level AMD GPU (2 compute units). It runs the
   sample scenes at Minimal (5–31 ms per 1080p frame at rest). The 30 fps / 100k-atom target has
   not been met or measured on integrated graphics. Intel integrated GPUs, AMD and Intel discrete
   GPUs and faster integrated GPUs were not available. Their tiers are measured on first start,
   not assumed, but those measurements have not been seen.
4. Quality tiers for NVIDIA GPUs other than the RTX 5090 come from published specifications and are
   unit-tested, but they have not been checked on those cards. Path tracing on AMD and Intel GPUs
   runs on the CPU.
5. A raster export renders each sample in a single GPU submission. On GPUs slower than the one
   measured, the speed-based export limit is an estimate from the measured tier, not a guarantee
   against a GPU reset.
6. **Updates are not signed.** Their integrity rests on HTTPS to github.com and on the checksum
   published with the same release, so whoever can publish releases in the repository can ship
   an update. Versions 1.0.0 and 1.0.1 have no updater and need one manual install of 1.1.0.
