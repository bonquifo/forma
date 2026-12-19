// Versioned FORMA document: scene hierarchy, saved views, model revisions,
// render settings and preserved source inputs.
#pragma once
#include "Camera.h"
#include "SceneObjects.h"
#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

namespace forma {

enum class BackgroundPreset { Graphite, Silver, Midnight };
QString backgroundKey(BackgroundPreset b);
BackgroundPreset backgroundFromKey(const QString& k);

struct RenderSettings {
    BackgroundPreset background = BackgroundPreset::Graphite;
    bool showGrid = true;
    bool groundShadow = true;
    double aoStrength = 0.9;
    double exposure = 1.0;
    LightingModel lighting = LightingModel::Raster;
    QString environment = QStringLiteral("studio-dark");
    double lightIntensity = 1.0;
    double lightSoftness = 0.35;
    int stillSamples = 256;      // path-traced samples per pixel for stills / refinement
    bool denoise = true;
    bool adaptive = true;
    bool showAxesGizmo = true;
    bool showLabels = true;
    bool operator==(const RenderSettings&) const = default;
    QJsonObject toJson() const;
    static RenderSettings fromJson(const QJsonObject& o);
};

struct SavedView {
    uint64_t id = 0;
    QString name;
    QString subtitle;                         // e.g. "3d xy"
    Camera camera;
    std::map<ObjectId, bool> visibility;      // object visibility at capture time
    std::map<ObjectId, int> clipSides;        // plane id -> ClipSide
    RenderSettings render;
    uint64_t revisionRef = 0;                 // optional model revision (0 = current model)
    bool operator==(const SavedView&) const = default;
};

struct ModelRevision {
    uint64_t id = 0;
    QString name;
    QDateTime created;
    std::map<ObjectId, SceneObjectPtr> objects; // geometry-bearing objects at capture time
};

struct SourceFile {
    QString name;          // original file name
    QString format;        // "xyz", "sdf", "pdb", "cif", "cube", "smiles"
    QByteArray bytes;      // original input, byte-for-byte
    QDateTime imported;
};

class Document {
public:
    Document();

    QString title = QStringLiteral("Untitled");
    QString filePath;           // empty until saved
    QString sceneKind;          // "silicon", "conformer", "orbital", "ethanol", ... (UI hints)
    uint64_t revision = 0;      // bumps on every model change (apply / undo / redo)
    QString uuid;               // stable document identity for autosave/recovery

    std::vector<ObjectId> order;  // global display order; children are ordered by their position here
    std::unordered_map<ObjectId, SceneObjectPtr> objects;
    std::vector<SavedView> savedViews;
    std::vector<ModelRevision> revisions;
    RenderSettings render;
    std::vector<SourceFile> sources;
    Camera homeCamera;
    QJsonObject metadata;

    ObjectId nextObjectId = 1;
    uint64_t nextViewId = 1;
    uint64_t nextRevisionId = 1;

    ObjectId allocateId() { return nextObjectId++; }
    const SceneObject* object(ObjectId id) const;
    SceneObjectPtr objectPtr(ObjectId id) const;
    std::vector<ObjectId> children(ObjectId parent) const;
    std::vector<ObjectId> descendants(ObjectId id) const;   // excludes id itself
    std::vector<ObjectId> roots() const { return children(kNoObject); }
    int depth(ObjectId id) const;
    /// Visible if the object and all ancestors are visible.
    bool effectivelyVisible(ObjectId id) const;
    const Structure* structure(ObjectId id) const;
    std::vector<ObjectId> objectsOfKind(ObjectKind k) const;
    ObjectId firstOfKind(ObjectKind k) const;

    /// Objects that reference the given object (planes, unit cells, measurements, nodal surfaces).
    std::vector<ObjectId> dependentsOf(ObjectId id) const;
    /// Measurements/annotations that reference any of the given atoms.
    std::vector<ObjectId> dependentsOfAtoms(ObjectId structureId, const std::vector<AtomId>& atoms) const;

    /// Insert or replace an object (used by commands and loaders). Order is appended if new.
    void putObject(SceneObjectPtr obj, int orderIndex = -1);
    void eraseObject(ObjectId id);
    Box3 sceneBounds(bool visibleOnly = true) const;
};

} // namespace forma
