// Scene objects.  Objects are immutable once shared (std::shared_ptr<const>),
// which makes undo snapshots, renderer snapshots and background-job revision
// checks cheap and thread-safe.  Edits copy, modify and swap.
#pragma once
#include "Lattice.h"
#include "Structure.h"
#include "Units.h"
#include <QString>
#include <QJsonObject>
#include <memory>
#include <variant>
#include <vector>

namespace forma {

using ObjectId = uint64_t;
constexpr ObjectId kNoObject = 0;

enum class ObjectKind {
    Group, Structure, UnitCell, Plane, Measurement, Annotation, Orbital, NodalSurfaces, Axes, Volume, Nucleus
};
QString objectKindKey(ObjectKind k);
ObjectKind objectKindFromKey(const QString& k);

enum class Representation { BallAndStick, SpaceFilling, Wireframe, Sticks, MolecularSurface, Ribbon };
QString representationName(Representation r);
QString representationKey(Representation r);
Representation representationFromKey(const QString& k);

enum class ColorScheme { Studio, Cpk, Uniform, PartialCharge };
QString colorSchemeKey(ColorScheme c);
ColorScheme colorSchemeFromKey(const QString& k);

struct AtomRef {
    ObjectId structure = kNoObject;
    AtomId atom = kNoAtom;
    int image[3] = {0, 0, 0};  // periodic image offset (supercell units) for minimum-image-free references
    bool operator==(const AtomRef& o) const {
        return structure == o.structure && atom == o.atom && image[0] == o.image[0] && image[1] == o.image[1] && image[2] == o.image[2];
    }
};
struct BondRef {
    ObjectId structure = kNoObject;
    BondId bond = 0;
    bool operator==(const BondRef& o) const { return structure == o.structure && bond == o.bond; }
};

struct GroupData {
    QString icon = QStringLiteral("group");  // UI hint: "group", "guides", "measurements", "overlays", "wavefunction", "model"
};

struct StructureData {
    std::shared_ptr<const Structure> structure;
    Representation rep = Representation::BallAndStick;
    ColorScheme colors = ColorScheme::Studio;
    double atomScale = 0.30;       // ball radius as fraction of vdW radius (ball-and-stick)
    double bondRadius = 0.11;      // Å
    bool showAtoms = true;
    bool showBonds = true;
    bool showBoundaryImages = true; // display-only copies of sites on the far cell faces
    uint32_t uniformColor = 0xC4C8CE;
    double roughness = 0.38;       // satin
    double metallic = 0.0;
};

struct UnitCellData {
    ObjectId structure = kNoObject;
    int cell[3] = {1, 1, 1};        // which conventional cell of the supercell is outlined
    uint32_t color = 0xFFFFFF;
    double lineWidth = 1.6;         // logical px
};

enum class ClipSide { None, Positive, Negative };
QString clipSideKey(ClipSide c);
ClipSide clipSideFromKey(const QString& k);
enum class PlaneExtent { UnitCell, Supercell, Viewport };
QString planeExtentKey(PlaneExtent e);
PlaneExtent planeExtentFromKey(const QString& k);

struct PlaneData {
    ObjectId structure = kNoObject;  // lattice owner (for Miller indices)
    bool useMiller = true;
    Miller hkl{1, 1, 1};
    Vec3 normal{0.57735026918962573, 0.57735026918962573, 0.57735026918962573}; // Cartesian unit normal
    Vec3 anchor;                      // reference point (Å) at offset 0; supercell centre by default
    double offset = 0.0;              // signed distance along normal from anchor, Å
    ClipSide clip = ClipSide::None;
    bool showPlane = true;
    uint32_t color = 0xE3A13B;        // amber
    double opacity = 0.35;
    PlaneExtent extent = PlaneExtent::Supercell;
    bool highlightSites = true;
    double highlightTolerance = 0.40; // Å
};

enum class MeasureType { Distance, Angle, Dihedral };
QString measureTypeKey(MeasureType t);
MeasureType measureTypeFromKey(const QString& k);

struct MeasurementData {
    MeasureType type = MeasureType::Distance;
    std::vector<AtomRef> refs;        // 2, 3 or 4 stable atom references
    bool minimumImage = false;        // periodic minimum-image vs direct Cartesian
    bool pinned = true;               // shown as overlay
    bool torsionEditor = false;       // dihedral with interactive rotation handle (conformer study)
    bool constraint = false;          // enforce target during geometry edits
    double target = 0.0;              // Å or degrees
    double tolerance = 0.01;          // Å or degrees
    bool lockLengths = true;          // torsion editor: keep adjacent bond lengths
    bool showReference = true;        // torsion editor: ghost of original + dotted guides
    QString note;
};

struct AnnotationData {
    QString text;
    bool anchoredToAtom = false;
    AtomRef atom;
    Vec3 point;                       // Å, when not anchored
    uint32_t color = 0xF0F2F5;
};

enum class OrbitalRep { Volumetric, Isosurface, PointCloud, Slice };
QString orbitalRepKey(OrbitalRep r);
OrbitalRep orbitalRepFromKey(const QString& k);
QString orbitalRepName(OrbitalRep r);

enum class LightingModel { Raster, PathTraced };
struct OrbitalData {
    int n = 3, l = 2, m = -2;          // real-harmonic index m (see Orbital.h for naming)
    double zEff = 1.0;                 // nuclear (or Slater effective) charge
    OrbitalRep rep = OrbitalRep::Volumetric;
    double isovalue = 0.0020;          // |ψ| threshold, a0^-3/2
    double opacity = 0.72;
    uint32_t phasePositive = 0x8FA8FF; // ψ > 0
    uint32_t phaseNegative = 0xF6A36E; // ψ < 0
    bool showNodes = true;
    bool showNodalPlanes = true;       // angular nodal surfaces
    bool showRadialNodes = false;      // radial nodal spheres
    bool showNodalLines = false;       // intersection lines of angular nodal planes
    int gridResolution = 160;          // samples per axis (quality)
    double extent = 0;                 // half-width of the sampled cube in a0 (0 = automatic)
    int pointSamples = 200000;         // reproducible |ψ|² samples for the point representation
    uint64_t seed = 20261218;
    Vec3 sliceNormal{0, 0, 1};
    double sliceOffset = 0;            // a0
    bool isolatedReference = false;    // opened from an atom in a compound
    QString referenceNote;
};

struct VolumeGrid;  // science/Volume.h
struct VolumeData {
    std::shared_ptr<const VolumeGrid> grid;
    double isovalue = 0.02;
    double opacity = 0.7;
    uint32_t positive = 0x8FA8FF, negative = 0xF6A36E;
    bool signedData = true;
    OrbitalRep rep = OrbitalRep::Volumetric;
    QString sourceName;
};

struct NucleusData {
    int z = 1;
    int a = 1;                         // mass number
    bool showComposition = true;       // conceptual quark-composition inset
};

struct AxesData { double length = 0; bool labels = true; };
struct NodalData { ObjectId orbital = kNoObject; };

using ObjectPayload = std::variant<GroupData, StructureData, UnitCellData, PlaneData, MeasurementData, AnnotationData,
                                   OrbitalData, NodalData, AxesData, VolumeData, NucleusData>;

struct SceneObject {
    ObjectId id = kNoObject;
    ObjectId parent = kNoObject;
    QString name;
    ObjectKind kind = ObjectKind::Group;
    bool visible = true;
    bool expanded = true;              // tree UI state, persisted
    ObjectPayload data;

    template <class T> const T* as() const { return std::get_if<T>(&data); }
    template <class T> T* asMut() { return std::get_if<T>(&data); }
};
using SceneObjectPtr = std::shared_ptr<const SceneObject>;

} // namespace forma
