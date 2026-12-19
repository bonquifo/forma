# FORMA project file (`.forma`), schema version 1

A `.forma` file is a ZIP archive. FORMA writes it atomically (to a temporary file that is then
renamed), so an interrupted save never leaves a truncated project. Autosave and recovery
snapshots use the same format.

| Entry | Content |
|---|---|
| `mimetype` | The ASCII text `application/x-forma-project` |
| `forma.json` | The manifest described below (UTF-8 JSON) |
| `volumes/<objectId>.f32` | Raw grid values of a volume object: little-endian float32, index (i·ny + j)·nz + k (z fastest, as in Gaussian Cube) |
| `sources/<n>-<file name>` | Byte-exact copy of each imported source file (CIF, PDB, SDF, XYZ, Cube…) |

## Units and conventions

* Lengths are in **ångström** and angles in **degrees**, in double precision. Orbital and volume
  grids store lengths in **bohr** (a₀ = 0.529177210544 Å, CODATA 2022). Every object that uses
  bohr says so in its `units` field.
* Object, view and revision ids are decimal strings, because they are 64-bit and JSON numbers are
  not. Atom and bond ids are numbers. They are stable: deleting an atom never renumbers the others.
* Colours are `#RRGGBB` strings.
* Vectors are `[x, y, z]` arrays.

## Opening safety

FORMA never runs code from a project file. On open it rejects:

* entries with absolute, drive, UNC or `..` paths, and symbolic links
* more than 4,096 entries, any entry over 1 GiB, more than 4 GiB uncompressed in total, or a
  compression ratio above 1,000 : 1 (zip-bomb guard)
* a missing `forma.json`, a `format` other than `forma-project`, or a `schemaVersion` newer than
  this FORMA supports (the error message names both versions)

Older schemas are migrated on load, and FORMA tells the user it did so. Schema 0 (pre-release)
used `items` and `miller` where schema 1 uses `objects` and `hkl`.

## `forma.json`

```json
{
  "format": "forma-project",
  "schemaVersion": 1,
  "application": "FORMA 1.0.0",
  "units": { "length": "angstrom", "angle": "degree", "orbitalLength": "bohr" },
  "document": { … },
  "objects": [ … ],
  "order": [ "1", "2", … ],
  "savedViews": [ … ],
  "revisions": [ … ],
  "render": { … },
  "sources": [ … ]
}
```

### `document`

| Key | Type | Meaning |
|---|---|---|
| `title` | string | Document title shown in the top bar |
| `uuid` | string | Stable identity of the document (used to match recovery snapshots) |
| `sceneKind` | string | `silicon`, `salt`, `crystal`, `conformer`, `molecule`, `orbital`, `volume`, `nucleus` or `empty` (selects the status-bar facts) |
| `nextObjectId`, `nextViewId`, `nextRevisionId` | string | Id counters, so new ids never reuse old ones |
| `homeCamera` | camera | The view that Home returns to |
| `metadata` | object | Free key–value data, for example `viewTitle` and `viewSubtitle` |

A **camera** is `{ "target": [x,y,z], "distance": Å, "yaw": °, "pitch": °, "orthographic": bool, "fovY": ° }`.
Z is up. Yaw turns about Z, and a positive pitch looks down onto the XY plane.

### `objects`

Every object has the same envelope, with kind-specific fields in `data`:

```json
{ "id": "4", "kind": "plane", "name": "Plane (111)", "parent": "2",
  "visible": true, "expanded": true, "data": { … } }
```

`parent` is `"0"` for top-level objects. `order` lists every object id in scene-tree order.

| `kind` | `data` fields |
|---|---|
| `group` | `icon` |
| `structure` | `structure` (below), `representation` (`ball-and-stick`, `space-filling`, `wireframe`, `sticks`, `surface`, `ribbon`), `colors` (`studio`, `cpk`, `uniform`, `partial-charge`), `atomScale`, `bondRadius`, `showAtoms`, `showBonds`, `showBoundaryImages`, `uniformColor`, `roughness`, `metallic` |
| `unit-cell` | `structure` (id), `cell` (`[i,j,k]` cell index), `color`, `lineWidth` |
| `plane` | `structure` (lattice owner id), `useMiller`, `hkl` (`[h,k,l]`), `normal`, `anchor`, `offset` (Å along the normal), `clip` (`none`, `positive`, `negative`: which side of the plane is clipped), `color`, `opacity`, `showPlane`, `extent` (`unit-cell`, `supercell`, `viewport`), `highlightSites`, `highlightTolerance` (Å) |
| `measurement` | `type` (`distance`, `angle`, `dihedral`), `refs` (atom references), `constraint`, `target`, `tolerance`, `minimumImage`, `pinned`, `note`, and for the torsion editor `torsionEditor`, `lockLengths`, `showReference` |
| `annotation` | `text`, `anchoredToAtom`, `atom` (atom reference), `point`, `color` |
| `orbital` | `n`, `l`, `m` (real-harmonic index), `zEff`, `isolatedReference`, `referenceNote`, `representation` (`volumetric`, `isosurface`, `points`, `slice`), `isovalue`, `opacity`, `phasePositive`, `phaseNegative`, `showNodes`, `showNodalPlanes`, `showNodalLines`, `showRadialNodes`, `gridResolution`, `pointSamples`, `seed` (string), `extent` (bohr; 0 = automatic), `sliceNormal`, `sliceOffset`, `units` (`bohr`) |
| `nodal-surfaces` | `orbital` (id of the orbital whose nodes are drawn) |
| `axes` | `length` (0 = automatic), `labels` |
| `volume` | `grid`: `title`, `comment`, `origin`, `axes` (three step vectors), `dims` (`[nx,ny,nz]`), `sourceUnit`, `valueUnit`, `atoms` (`{z, charge, pos}`), `data` (archive path of the `.f32` entry), `encoding` (`float32-le`); and `isovalue`, `signed`, `positive`, `negative`, `opacity`, `representation`, `sourceName` |
| `nucleus` | `z` (protons), `a` (nucleons), `showComposition` |

An **atom reference** is `{ "structure": "<id>", "atom": <atom id>, "image": [i,j,k] }`. `image` is
the periodic image offset, used for measurements across cell boundaries.

### Structure

Atom and bond properties are stored as parallel arrays (columns). Optional columns are written
only when some atom has a non-default value.

| Key | Type | Meaning |
|---|---|---|
| `name`, `kind` | string | `kind` is `molecule`, `crystal` or `particle` |
| `sourceFormat` | string | Format the structure was imported from (`cif`, `pdb`, `sdf`, `xyz`, `smiles`, `generated`…) |
| `connectivityInferred` | bool | True when the bonds were perceived from distances, not read from the file |
| `nextAtomId`, `nextBondId` | number | Id counters |
| `warnings` | string[] | Import or validation warnings, shown to the user |
| `atoms.id`, `atoms.element` | number[] | Stable id and atomic number Z |
| `atoms.position` | number[] | Flattened `x,y,z` triples in Å (Cartesian) |
| `atoms.charge`, `atoms.isotope`, `atoms.label`, `atoms.occupancy`, `atoms.frozen`, `atoms.parity`, `atoms.explicitH` | optional | Formal charge, isotope mass number, site label, occupancy, frozen during relaxation, stereo parity, explicit hydrogen count |
| `atoms.basisIndex`, `atoms.cellImage` | optional | For crystals: the basis site the atom came from, and its `i,j,k` cell (flattened) |
| `atoms.atomName`, `atoms.resName`, `atoms.chain`, `atoms.resSeq`, `atoms.hetero` | optional | PDB residue data |
| `bonds.id`, `bonds.a`, `bonds.b` | number[] | Stable bond id and the two atom ids |
| `bonds.order` | number[] | 1 single, 2 double, 3 triple, 4 aromatic, 0 unknown |
| `bonds.stereo`, `bonds.inferred` | arrays | Wedge/hash stereo flag; true when the bond was perceived |
| `bonds.image` | optional number[] | Periodic image offset of atom `b` (flattened `i,j,k`) |
| `crystal` | object, optional | `cell` (`a`, `b`, `c` in Å, `alpha`, `beta`, `gamma` in °), `spaceGroup` (Hermann–Mauguin), `spaceGroupNumber`, `symmetryValid`, `symmetryNote`, `basis` (`{element, frac, label, occupancy, charge}`), `replication` (`[na,nb,nc]`), `periodic` |

### `savedViews`

`{ "id", "name", "subtitle", "camera", "visibility", "clip", "render", "revision" }`.
`visibility` maps object ids to booleans. `clip` and `render` hold the view's section clipping and
display overrides. `revision` names the model revision the view was saved against, so opening the
view can show that the model has changed since.

### `revisions`

`{ "id", "name", "created" (ISO 8601), "objects": [ … ] }`. `objects` is a full copy of the scene
objects at capture time, in the same envelope as above. Ghost and side-by-side comparison read
revisions from here.

### `render`

`background` (`graphite`, `silver`, `midnight`), `showGrid`, `groundShadow`, `aoStrength`,
`exposure`, `lighting` (`raster` or `pathtraced`), `environment`, `lightIntensity`,
`lightSoftness`, `stillSamples`, `denoise`, `adaptive`, `showAxesGizmo`, `showLabels`.

### `sources`

`{ "name", "format", "path", "sha256", "imported", "bytes" }`, one per imported file. `path` points
to the byte-exact copy inside the archive, and `sha256` lets FORMA verify it on load.
