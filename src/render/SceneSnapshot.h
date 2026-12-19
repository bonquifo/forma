// Immutable, render-ready snapshot of a document (+ selection, hover and edit
// previews).  Built on the GUI thread, consumed by the GPU renderer, the CPU
// picker and the path tracer.  Positions are float, relative to `origin`
// (camera-relative / RTC rendering keeps precision for large coordinates).
#pragma once
#include "GpuInfo.h"
#include "GeometryCache.h"
#include "core/Document.h"
#include "core/Selection.h"
#include <QString>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace forma {

enum InstanceFlag : uint32_t {
    kFlagSelected = 1u << 0,
    kFlagHovered = 1u << 1,
    kFlagPlaneHighlight = 1u << 2,   // eligible for section-plane site highlighting
    kFlagImage = 1u << 3,            // display-only periodic boundary copy
    kFlagEmphasis = 1u << 4,         // torsion bond / active handle
    kFlagNoClip = 1u << 5,
    kFlagGhost = 1u << 6,
    // bits 16..23 roughness (0..255), 24..31 metallic (0..255)
};
inline uint32_t packMaterial(double rough, double metal) {
    return (uint32_t(std::clamp(rough, 0.0, 1.0) * 255.0 + 0.5) << 16) | (uint32_t(std::clamp(metal, 0.0, 1.0) * 255.0 + 0.5) << 24);
}
/// RGBA8 in memory order (R first), alpha 0..1.
inline uint32_t packColor(uint32_t rgb, double alpha = 1.0) {
    uint32_t r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255, a = uint32_t(std::clamp(alpha, 0.0, 1.0) * 255.0 + 0.5);
    return r | (g << 8) | (b << 16) | (a << 24);
}

struct SphereInstance { float x, y, z, r; uint32_t color, flags; uint32_t pick; float pad; };                 // 32 B
struct TubeInstance { float ax, ay, az, r; float bx, by, bz; uint32_t flags; uint32_t colorA, colorB, pick; float pad; }; // 48 B
enum LineFlag : uint32_t { kLineDepthTest = 1, kLineHiddenPass = 2 };
struct LineInstance { float ax, ay, az, width; float bx, by, bz, dash; uint32_t color; float gap; uint32_t flags; float pad; }; // 48 B
struct PointInstance { float x, y, z, size; uint32_t color; float pad0, pad1, pad2; };                       // 32 B

struct MeshDraw {
    std::shared_ptr<const Mesh> mesh;  // positions in world Å
    Vec3 translate;                    // world offset applied to the mesh
    double scale = 1.0;                // uniform scale applied before translate
    uint32_t color = 0xFFFFFF;
    double opacity = 1.0;
    double roughness = 0.5, metallic = 0.0;
    bool transparent = false;
    bool clip = true;
    bool rim = false;                  // fresnel rim emphasis (nodal surfaces, shells)
    double emissive = 0.0;
    bool selected = false;
    ObjectId object = kNoObject;
};

struct VolumeDraw {
    std::shared_ptr<const OrbitalVolume> volume;
    ObjectId object = kNoObject;
    double iso = 0.002;                // |ψ| threshold, a0^-3/2
    double opacity = 0.72;
    uint32_t positive = 0x8FA8FF, negative = 0xF6A36E;
    bool slice = false;
    Vec3 sliceNormal{0, 0, 1};
    double sliceOffset = 0;            // Å
};

struct LabelItem {
    enum Kind { Measurement, Torsion, Axis, AtomId, Note, Info } kind = Measurement;
    Vec3 world;
    QString text;
    ObjectId object = kNoObject;
    bool selected = false;
};

struct PlaneHandle { ObjectId plane = kNoObject; Vec3 world, normal; };

struct TorsionGizmo {
    ObjectId measurement = kNoObject, structure = kNoObject;
    AtomId atoms[4] = {0, 0, 0, 0};
    Vec3 center, axis, u, v;           // ring frame: u = reference direction (original d), v = axis × u
    double radius = 1.3;
    double current = 0, original = 0;  // degrees
    Vec3 originalD;                    // world position of the 4th atom before the pending edit
    bool preview = false;
};

struct PlanePick { ObjectId object; std::vector<Vec3> polygon; Vec3 normal; };
struct VolumePick { ObjectId object; std::shared_ptr<const OrbitalVolume> volume; double iso; };

struct SceneSnapshot {
    uint64_t stamp = 0;                // unique per build
    uint64_t docRevision = 0;
    Vec3 origin;
    Box3 bounds;                       // world
    double sceneRadius = 10;

    std::vector<SphereInstance> spheres, ghostSpheres;
    std::vector<TubeInstance> tubes, ghostTubes;
    std::vector<std::pair<ObjectId, AtomId>> pickAtoms;     // SphereInstance::pick index
    std::vector<std::pair<ObjectId, BondId>> pickBonds;     // TubeInstance::pick index
    std::vector<LineInstance> lines;
    std::vector<MeshDraw> meshes;
    std::optional<VolumeDraw> volume;
    std::vector<PointInstance> points;
    bool pointsAdditive = true;

    bool clipEnabled = false;
    Vec3 clipNormal;                   // fragments with dot(n, p) > d are removed (world)
    double clipD = 0;
    bool highlightEnabled = false;
    Vec3 highlightNormal;
    double highlightD = 0, highlightTol = 0.4;
    uint32_t highlightColor = 0xE3A13B;

    double groundZ = 0;
    bool showGround = true, showGrid = true, shadows = true;
    RenderSettings render;
    QString unitsLabel = QStringLiteral("\u00C5");

    std::vector<LabelItem> labels;
    std::optional<PlaneHandle> planeHandle;
    std::optional<TorsionGizmo> torsion;
    std::vector<PlanePick> planes;
    std::vector<VolumePick> volumes;
    std::vector<std::pair<ObjectId, std::vector<Vec3>>> meshPickPoints; // coarse proxies for mesh picking

    size_t atomCount = 0, bondCount = 0;  // physical (not display copies)
};
using SnapshotPtr = std::shared_ptr<const SceneSnapshot>;

struct SnapshotInput {
    const Document* doc = nullptr;
    const Selection* selection = nullptr;
    Hover hover;
    std::unordered_map<ObjectId, SceneObjectPtr> overrides;   // live previews (never in history)
    uint64_t revisionOverride = 0;     // render this model revision instead of the current model
    uint64_t ghostRevision = 0;        // overlay this revision as a translucent ghost
    std::optional<TorsionGizmo> torsionReference;              // original angle / 4th-atom position for Show reference
    ObjectId referenceObject = kNoObject;                      // structure whose committed geometry is ghosted
    std::shared_ptr<const StructureData> referenceStructure;   // (pending edit preview: shows what will change)
    int quality = 1;                   // 0 draft, 1 interactive, 2 high
    const RenderProfile* profile = nullptr;                    // caps for this build (default: the active profile)
};

SnapshotPtr buildSnapshot(const SnapshotInput& in);

/// Section polygon of a plane object for its configured extent (world Å).
std::vector<Vec3> planePolygon(const Document& doc, const PlaneData& p, const std::unordered_map<ObjectId, SceneObjectPtr>* overrides = nullptr);

} // namespace forma
