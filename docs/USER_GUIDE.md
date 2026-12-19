# FORMA user guide

FORMA is a desktop CAD application for atomic structures: crystals, molecules, particles,
atomic orbitals and nuclei. It runs entirely on your computer. It needs no account, and it never
runs code from the files it opens. Its only network request is the [update check](#updates),
which you can turn off.

## Contents

1. [Getting started](#getting-started)
2. [The window](#the-window)
3. [Navigating the viewport](#navigating-the-viewport)
4. [Selecting](#selecting)
5. [Editing and the inspector](#editing-and-the-inspector)
6. [Crystals](#crystals)
7. [Molecules](#molecules)
8. [Orbitals, volumes and nuclei](#orbitals-volumes-and-nuclei)
9. [Measurements](#measurements)
10. [Saved views, revisions and comparison](#saved-views-revisions-and-comparison)
11. [Files: open, import, save, export](#files)
12. [Rendering and images](#rendering-and-images)
13. [Layout, accessibility and preferences](#layout-accessibility-and-preferences)
14. [Background jobs, autosave and recovery](#background-jobs-autosave-and-recovery)
15. [Updates](#updates)
16. [Scientific notes and limits](#scientific-notes-and-limits)

## Getting started

FORMA opens on the **Silicon study**: a 4 × 4 × 4 diamond-cubic supercell (512 atoms) cut by a
(111) section plane. Two other launch scenes are on the **Assets** tab and in **File ▸ Open sample**:

* **Conformer study**: N-[6-(4-methoxyphenyl)pyridin-3-yl]acetamide, with its biaryl torsion
  open in the dihedral editor.
* **Orbital study**: the hydrogen 3d xy wavefunction, with its two nodal planes.

The Assets tab also lists sodium chloride, ethanol, biphenyl, cyclohexane, L-alanine, crambin
(PDB 1CRN), a triclinic test cell, silicon read from CIF, the hydrogen 3p z orbital and a
silicon-28 nucleus.

To start your own work, use **File ▸ New** (Ctrl+N), **File ▸ Open** (Ctrl+O), **Import
structure** (Ctrl+I) or **New molecule from SMILES** (Ctrl+Shift+N). You can also drop a file
onto the viewport.

## The window

| Area | What it holds |
|---|---|
| Top bar | FORMA menu (File, Edit, View), the document title (a dot marks unsaved changes), undo and redo, Export |
| Tool bar | Select, Transform, Measure, Section and Annotate tools (each has a menu of options), and the 1, 2, 3 and 4-viewport layouts |
| Scene dock (left) | **Scene** tab: search (Ctrl+F) and the object tree with visibility toggles. **Saved views** below it, with thumbnails. **Assets** tab: samples |
| Viewport | The 3D view. Its title and subtitle name the scene and projection (click the projection to switch between perspective and orthographic). The axis gizmo is top right, the camera controls bottom centre |
| Inspector (right) | Properties of the selection, with Apply and Revert when an edit is pending |
| Status bar | Job state and messages on the left; scene facts on the right (atom and bond counts, cell, lattice constant, space group, cursor position, resolution, samples) |

Drag a dock edge to resize it, and double-click the edge to restore its default width. **Tab**
(with the viewport focused) hides or shows both docks, and **F11** toggles full screen. FORMA
remembers its layout. **View ▸ Restore default layout** resets it.

In the scene tree, the chevron expands or collapses an object and the eye toggles visibility.
F2 or a double-click renames. Right-click opens the object's context menu.
Arrow keys move through the tree.

## Navigating the viewport

| Action | How |
|---|---|
| Orbit | Right drag, middle drag, or Alt + left drag |
| Pan | Shift + middle drag |
| Zoom | Mouse wheel (zooms toward the point under the cursor), or Ctrl + middle drag |
| Fit everything | **F** |
| Frame the selection | **Shift+F** |
| Home view | **Home** |
| Axis views | **1** front, **3** right, **7** top, **0** isometric, **5** perspective/orthographic; or click an axis label on the gizmo |

The camera pill at the bottom of the viewport has orbit, pan and zoom modes (left drag then does
that action), plus fit and home buttons.

## Selecting

* Click an atom, bond or object to select it. **Shift** adds to the selection, **Ctrl** toggles.
* Drag on empty space to box-select atoms. The same modifiers apply.
* **Ctrl+A** selects all atoms and **Ctrl+Shift+A** clears the selection. **Esc** cancels the
  current operation first, then clears the selection.
* Selected items get an outline and a tint, so the selection doesn't rely on colour alone.

## Editing and the inspector

Every change can be undone (**Ctrl+Z**) and redone (**Ctrl+Y** or **Ctrl+Shift+Z**). A slider drag
or a viewport drag is one undo step, not one per frame.

Edits follow two policies:

* **Immediate** edits apply as you make them: section planes, orbital settings, display and
  rendering options.
* **Pending** edits preview first and change nothing until you click **Apply** (Ctrl+Enter) or
  **Revert**: torsion angles, atom element and position changes, and crystal geometry
  (replication, lattice). If you select something else while an edit is pending, FORMA asks you
  to **Apply**, **Revert** or **Stay**.

**Delete** (Delete key) first shows what will be removed, including dependent objects such as
measurements on the deleted atoms. In a crystal you can delete one site (a vacancy) or every
symmetry-equivalent site.

**Typed transforms**: press **G** (move) or **R** (rotate). Optionally press X, Y or Z to lock an
axis, type a value, then press **Enter** to commit or **Esc** to cancel. With the Transform tool
you can also drag atoms directly. The move is committed when you release the mouse.

Press **Ctrl+K** for the command palette, which runs any command by name. **F1** or **?** lists
every shortcut. The full list is also in `SHORTCUTS.md`.

## Crystals

* **Supercells**: select the structure and set the replication along a, b and c in the inspector
  (pending edit). Atom and bond counts in the status bar are always recomputed from the model.
* **Section planes**: **Section ▸ Add plane (111) / (100) / (110)**, or the Section tool. A plane
  is defined by Miller indices (h k l) or a free normal, plus an offset along the normal. You can
  drag the square handle in the viewport to move it. The inspector reports the interplanar
  spacing d(hkl) and the area of the plane's section through one unit cell. **Clip side** cuts
  the structure away on one side. **Advanced** highlights the atoms that lie on the plane, within
  a tolerance you set. (000) is rejected because it doesn't define a plane.
* **Vacancies and substitutions**: select atoms and delete them, or change their element in the
  inspector (pending edit, one undo step).
* **Crop to sphere** (Structure menu) keeps the atoms within a radius of the supercell centre
  and turns the crystal into a finite particle.
* **Analyze surface sites** selects the under-coordinated atoms of a particle or slab and reports a histogram of coordination numbers.
* **Boundary images**: atoms bonded across the cell boundary are drawn as periodic images, so the
  bonding looks complete.

## Molecules

* **SMILES**: Ctrl+Shift+N builds a 3D molecule with RDKit (ETKDGv3 embedding, then MMFF94). It
  runs as a background job.
* **Hydrogens**: Structure ▸ Add hydrogens or Remove hydrogens.
* **Validate structure** reports valence problems, steric clashes, coincident atoms and disconnected fragments.
* **Torsion editor**: select a dihedral measurement (or four bonded atoms, then measure). Set the
  angle with the field, the slider, the dial, or by dragging the ring in the viewport. The side
  of the molecule beyond the rotatable bond moves rigidly. **Lock lengths** keeps bond lengths
  fixed, and **Show reference** draws the original geometry as a ghost. A bond inside a ring
  can't be rotated, and FORMA explains why.
* **Relax geometry**: Ctrl+R (MMFF94) or Structure ▸ Relax (UFF). Runs in the background, can be
  cancelled, and is one undo step. Frozen atoms stay put.
* **Representations**: ball and stick, space filling, sticks, wireframe, molecular surface and
  ribbon (for proteins). Set it in the inspector.

## Orbitals, volumes and nuclei

* **Hydrogen-like orbitals** for n ≤ 4: pick the state (for example 3d xy) in the inspector. They
  can be shown as a volumetric density, an isosurface at a chosen isovalue, a point cloud, or a
  slice. The two phase colours show the sign of ψ. The inspector lists the nodal planes and
  radial nodes, and the **Physics** section gives the energy (−13.6057 eV · Z²/n²), ⟨r⟩ and the
  radii of the radial nodes.
* **Drill down**: select one atom and press Ctrl+Down to open a hydrogen-like reference orbital
  for its outermost electron. For atoms other than hydrogen it uses a Slater effective nuclear
  charge and is labelled as qualitative. From an orbital, Ctrl+Down opens the nucleus.
  Ctrl+Up, or a click on the breadcrumb in the top bar, goes back up. Your selection is kept.
* **Nucleus**: a schematic of protons and neutrons, with an inset showing the quark content of a
  nucleon. It is labelled as a schematic.
* **Cube files**: Gaussian Cube grids open as volume objects with isosurfaces. **File ▸ Export
  orbital grid (Cube)** writes an orbital out as a Cube file.

## Measurements

Choose the Measure tool (**M**), then click two atoms for a distance, three for an angle or four
for a dihedral. You can also select the atoms and press **Ctrl+M**. Measurements are scene
objects: they update when the geometry changes. They can carry a note, use the minimum-image
convention across periodic boundaries, and act as constraints with a target value and tolerance.
If a measurement becomes undefined (a deleted atom, collinear atoms for a dihedral), FORMA says
why instead of showing a number.

## Saved views, revisions and comparison

* **Saved views** store the camera, visibility, clipping and display settings. Click **+** to add
  one, click a thumbnail to go to it, and use the **…** menu to update, rename, duplicate,
  reorder or delete it.
* **Model revisions** (Structure ▸ Capture model revision) store a snapshot of the model. **Compare
  with revision** shows that revision as a ghost over the current model, or side by side in two
  viewports. **Stop comparing** returns to normal.

## Files

| Format | Open / import | Save / export |
|---|---|---|
| FORMA project `.forma` | ✓ | ✓ (with views, revisions, render settings and the imported source files) |
| CIF | ✓ (symmetry expanded with Gemmi) | ✓ (P 1 with all sites; an unedited supercell is written as its conventional cell) |
| XYZ | ✓ (bonds inferred, marked as inferred) | ✓ |
| MOL / SDF | ✓ | ✓ |
| PDB | ✓ (residues and chains kept) | ✓ |
| SMILES `.smi` | ✓ (via RDKit) | — |
| Gaussian Cube | ✓ (volume) | ✓ (orbital grid) |
| glTF binary `.glb` | — | ✓ (3D model of the current scene) |
| PNG | — | ✓ (see below) |

**Open** replaces the document (FORMA asks first if there are unsaved changes). **Import** adds the
structure to the current scene. Warnings from reading a file, such as inferred bonds or partial
occupancies, appear in the inspector and stay attached to the structure.

The full `.forma` format is documented in `PROJECT_SCHEMA.md`.

## Rendering and images

The viewport renders with the GPU: Vulkan by default, then Direct3D 12 or OpenGL 3.3 if Vulkan is
unavailable. On a machine without a working GPU driver, FORMA uses Direct3D 12 on WARP, Windows'
software rasterizer, which is slower but complete. The About dialog shows the backend in use, and
`FORMA.exe --backend vulkan|d3d12|d3d11|opengl|warp` requests one; if this machine cannot provide it
(no Vulkan driver, or OpenGL older than 3.3), FORMA says so in its log and chooses automatically.
The viewport uses soft studio lighting, ambient occlusion, a ground shadow and
anti-aliasing. When the view stops moving, the image keeps refining for a few frames.

### GPU detection and graphics quality

At startup FORMA lists the graphics adapters and renders on the best one: an NVIDIA GPU if there is
one, then any other dedicated GPU, then integrated graphics. On laptops with both an integrated and
an NVIDIA GPU, FORMA asks Windows for the NVIDIA GPU. If you set FORMA to **Power saving** in
Windows Settings ▸ System ▸ Display ▸ Graphics, FORMA respects that and renders on the integrated
GPU. For NVIDIA GPUs it reads the GPU's architecture, CUDA core count, clock and memory from the
NVIDIA driver and picks a quality tier:

| Tier | Examples (desktop GPUs) | Anti-aliasing | Shadow map | Ambient occlusion | Orbital grid (view / still) | Path-tracer bounces |
|---|---|---|---|---|---|---|
| Ultra | RTX 5090, 5080, 4090, 4080 | 8× MSAA | 4096² | 24 samples | 320³ / 448³ | 6 |
| High | RTX 4070, 3080 | 4× MSAA | 2048² | 16 samples | 192³ / 256³ | 4 |
| Medium | RTX 4060, 3060, 3070 Ti, GTX 1080 Ti | 4× MSAA | 2048² | 12 samples | 160³ / 224³ | 3 |
| Low | RTX 2060, GTX 1080 and smaller; under 6 GB of video memory | 2× MSAA | 1024² | 8 samples | 128³ / 192³ | 3 |
| Minimal | Entry-level integrated graphics (measured) | none | 1024² | 6 samples | 96³ / 160³ | 3 |

The tier follows the GPU's FP32 throughput (laptop GPUs count at 70 %, because they hold lower
clocks). It is lowered when video memory is short (Ultra needs 12 GB, High 8 GB, Medium 6 GB).
GPUs older than Turing (RTX 20 series) are capped at Medium. The software rasterizer uses Minimal.

**Integrated graphics and other GPUs.** Intel, AMD and other non-NVIDIA GPUs don't report
comparable specifications, so FORMA measures them instead. The first time it starts on such a GPU,
it renders two reference scenes at 1920 × 1080 with each tier's settings, from Minimal upwards: a
silicon lattice (atoms, bonds, shadows and ambient occlusion) and a 3d orbital (the volume ray
march). It picks the highest tier whose heavier scene meets that tier's frame budget: 60 fps at
1080p for Low, 60 fps at 1440p for Medium, 60 fps at 4K for High and 120 fps at 4K for Ultra.
This takes one to two seconds on entry-level integrated graphics. FORMA keeps the result for that GPU,
driver version and graphics API, so it measures again only after a driver update.
**Preferences ▸ Graphics ▸ Measure again** repeats the measurement. Integrated GPUs use system
memory, and FORMA budgets up to half of it for rendering.

**Preferences ▸ Graphics** (Ctrl+,) shows the GPU, its architecture or driver, its memory and the
renderer in use. **Graphics processor** (shown when the computer has more than one GPU) is
Automatic or a specific GPU; the change applies the next time FORMA starts. **Quality** is
Automatic (the detected or measured tier) or a fixed tier. The choice is kept between sessions
and applies immediately. OpenGL always renders on the GPU that drives the display: if you choose
another GPU with OpenGL, the dialog says so; use Vulkan or Direct3D for that GPU.

**Dynamic resolution while navigating** keeps the camera responsive on very large models and on
integrated graphics. While you orbit, pan or zoom, FORMA measures the GPU time of each frame. If
frames take longer than your display's refresh interval (or 1/60 s at the Low and Minimal tiers),
it lowers the render scale in steps: to 60 % at Ultra, 50 % at High, Medium and Low, and 35 % at
Minimal. The badge "Render scale N % while moving" appears while it is active. As soon as the
camera stops, the viewport returns to full resolution and refines as usual. Turn it off in
Preferences ▸ Graphics.

Command-line options:

* `FORMA.exe --gpu-info` prints the adapters, the chosen tier, the measurements and the CUDA status as JSON.
* `--gpu <index>` (or the environment variable `FORMA_GPU`) renders on another adapter for that session.
* `--quality ultra|high|medium|low|minimal|auto` sets the tier for one session.
* `--calibrate` measures the GPU, prints the result and exits.

### Path tracing

**Path-traced preview** (View menu, or **Model** in the inspector's Lighting section) replaces the
viewport with a progressive path-traced image. On an NVIDIA GPU (RTX 20 series or newer) it runs
with CUDA; otherwise it uses all CPU cores. The CUDA tracer is included in FORMA. It needs only
a current NVIDIA display driver (one that supports CUDA 13), not a CUDA toolkit. With an older
driver, Preferences ▸ Graphics says so and path tracing runs on the CPU. The badge
shows where it runs, for example "Path traced (CUDA · NVIDIA GeForce RTX 5090) · 96 / 256 spp".
Both devices run the same tracer and give the same image, within noise. **Path trace on the GPU
(CUDA)** in Preferences ▸ Graphics switches to the CPU. If the GPU reports an error during a
render, FORMA continues on the CPU. Raster images are always labelled as raster. On a laptop whose
viewport renders on integrated graphics, path tracing still uses the NVIDIA GPU.

### Export image

**Export image** (Ctrl+E) writes a PNG at the viewport size, 1080p, 1440p, 4K UHD, 5K, 8K UHD
(7680 × 4320) or a custom size. You can choose the raster or path-traced renderer and the number of
samples per pixel, a transparent background, and whether to include labels and overlays. Line
widths, labels and point sizes scale with the image, so a 4K or 8K export looks like an enlarged
viewport. Path-traced stills run as a background job, and the PNG records the renderer, device,
samples and bounces.

The dialog shows the largest image this computer can render. For raster exports this is limited by
the GPU's texture size and video memory. On measured GPUs, such as integrated graphics, it is also
limited by speed: Windows resets a GPU that stays busy for about two seconds, so FORMA offers
only sizes whose every rendering pass stays near one second. On an entry-level integrated GPU that
is about 24 megapixels (5K, not 8K) at the Minimal tier; the path tracer renders larger images.
For path-traced exports the limit is GPU memory (CUDA) or system memory (CPU). Sizes that don't
fit are not offered. Very large raster exports lower the anti-aliasing sample count to fit in
video memory; the accumulated frames still smooth edges. Raster exports render over several
frames, so a slow GPU is never kept busy long enough to be reset; the viewport updates less often
until the export is done.

Backgrounds are **Graphite studio**, **Silver studio** and **Midnight**. The ground grid is Shift+G
and labels are L.

## Layout, accessibility and preferences

* **Viewports**: Ctrl+1 to Ctrl+4 switch between one, two, three and four panes. The extra panes
  show orthographic top, front and right views. The active pane has an outline, and the tools act
  on it.
* **Scaling**: FORMA follows the Windows display scale and works from 1280 × 720 windows up to
  8K displays. Window sizes from 1280 × 720 to 3840 × 2160 at display scales of 100–300 % (up to
  7680 × 4320 pixels) are tested. In narrow windows, tool labels collapse to icons. On short
  windows the scene tree keeps at least 45 % of the left panel.
* **Keyboard**: every command has a shortcut or is in the command palette. Focus is always
  visible, and Tab moves through the controls (except in the viewport, where Tab toggles the
  docks; use Shift+Tab to leave the viewport).
* **Screen readers**: controls, tree rows and the viewport have accessible names and descriptions.
* **Reduce motion** turns off camera animations. **High contrast** strengthens separators, focus
  rings and text. Both follow the Windows settings on first launch and can be changed in
  **Preferences** (Ctrl+,).

## Background jobs, autosave and recovery

Long operations (SMILES embedding, relaxation, path-traced stills, large imports) run in the
background. The status bar shows their progress. Its cancel button, **Esc** or the command
**Cancel background job** stops them. A
result that arrives after you have changed the model in a way that conflicts with it is
discarded, not applied to the wrong state.

While there are unsaved changes, FORMA autosaves every minute to your local application-data
folder. If FORMA did not shut down normally, it offers the autosaved documents at the next
launch. Saving or discarding them clears them.

## Updates

FORMA asks its releases page on github.com whether a newer version exists, a few seconds after it
starts and then every 12 hours while it runs. The request sends nothing about you, your computer or
your documents. Turn it off with **Edit ▸ Preferences ▸ Updates ▸ Check for updates
automatically**; **View ▸ Help ▸ Check for updates…** (or the command palette) checks once.

When a newer version exists, the title bar shows **New update available!** and its version
(**Update to** in narrow windows). Click it to update:

1. FORMA downloads the new version. The update window and the title bar show the progress. **Hide**
   keeps it going while you work, and **Cancel** stops it.
2. FORMA checks the download against the checksum published with the release and unpacks it. A
   download that does not match is deleted and not installed.
3. FORMA closes. If the document has unsaved changes, it asks you to save them first, as it does
   when you quit. A running background job is stopped.
4. The new version replaces the program folder, starts, reopens your document from its saved file
   and says which version it was updated from. Settings, recent files and autosaves are kept, and
   so are files you added to the program folder.

If the new version does not start, FORMA puts the previous version back and starts it. The steps
are logged in `update.log` in `%LOCALAPPDATA%\FORMA\FORMA`.

Installed and portable copies both update in place. A portable folder keeps its name, so it may
still contain the old version number. FORMA can only update itself where you are allowed to
write; otherwise the update window links to the release, so you can download it there. The update
packages are not code-signed: their integrity rests on the HTTPS connection to GitHub and on the
checksum from the same release.

Versions 1.0.0 and 1.0.1 have no updater. Install 1.1.0 over them once by hand; later versions
then arrive this way.

## Scientific notes and limits

* Coordinates are stored in ångström in double precision. Orbital grids use bohr, converted
  with CODATA 2022 constants.
* Counts shown anywhere (atoms, bonds, stoichiometry, space group) are computed from the model,
  never typed in. For example, NaCl 5 × 5 × 5 has 500 Na and 500 Cl.
* Hydrogen-like orbitals are exact for one-electron atoms. For other elements, the drill-down
  orbital is a qualitative Slater-screened reference, not a many-electron calculation.
* MMFF94 and UFF are classical force fields. They are suitable for organic molecules and
  conformers, not for metals, ionic crystals or bond breaking.
* The nucleus view is a schematic. It doesn't model the nucleus's shape or the positions of
  individual nucleons.
