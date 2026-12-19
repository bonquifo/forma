#include "Document.h"
#include "Elements.h"
#include <QJsonArray>
#include <QUuid>
#include <algorithm>
#include <unordered_set>

namespace forma {

QString backgroundKey(BackgroundPreset b) {
    switch (b) {
    case BackgroundPreset::Graphite: return QStringLiteral("graphite");
    case BackgroundPreset::Silver: return QStringLiteral("silver");
    case BackgroundPreset::Midnight: return QStringLiteral("midnight");
    }
    return QStringLiteral("graphite");
}
BackgroundPreset backgroundFromKey(const QString& k) {
    if (k == QLatin1String("silver")) return BackgroundPreset::Silver;
    if (k == QLatin1String("midnight")) return BackgroundPreset::Midnight;
    return BackgroundPreset::Graphite;
}

QJsonObject RenderSettings::toJson() const {
    return QJsonObject{{"background", backgroundKey(background)},
                       {"showGrid", showGrid},
                       {"groundShadow", groundShadow},
                       {"aoStrength", aoStrength},
                       {"exposure", exposure},
                       {"lighting", lighting == LightingModel::PathTraced ? "path-traced" : "raster"},
                       {"environment", environment},
                       {"lightIntensity", lightIntensity},
                       {"lightSoftness", lightSoftness},
                       {"stillSamples", stillSamples},
                       {"denoise", denoise},
                       {"adaptive", adaptive},
                       {"showAxesGizmo", showAxesGizmo},
                       {"showLabels", showLabels}};
}

RenderSettings RenderSettings::fromJson(const QJsonObject& o) {
    RenderSettings r;
    r.background = backgroundFromKey(o.value("background").toString());
    r.showGrid = o.value("showGrid").toBool(r.showGrid);
    r.groundShadow = o.value("groundShadow").toBool(r.groundShadow);
    r.aoStrength = clampd(o.value("aoStrength").toDouble(r.aoStrength), 0, 2);
    r.exposure = clampd(o.value("exposure").toDouble(r.exposure), 0.1, 8);
    r.lighting = o.value("lighting").toString() == QLatin1String("path-traced") ? LightingModel::PathTraced : LightingModel::Raster;
    r.environment = o.value("environment").toString(r.environment);
    r.lightIntensity = clampd(o.value("lightIntensity").toDouble(r.lightIntensity), 0, 4);
    r.lightSoftness = clampd(o.value("lightSoftness").toDouble(r.lightSoftness), 0, 1);
    r.stillSamples = std::clamp(o.value("stillSamples").toInt(r.stillSamples), 1, 65536);
    r.denoise = o.value("denoise").toBool(r.denoise);
    r.adaptive = o.value("adaptive").toBool(r.adaptive);
    r.showAxesGizmo = o.value("showAxesGizmo").toBool(r.showAxesGizmo);
    r.showLabels = o.value("showLabels").toBool(r.showLabels);
    return r;
}

Document::Document() { uuid = QUuid::createUuid().toString(QUuid::WithoutBraces); }

const SceneObject* Document::object(ObjectId id) const {
    auto it = objects.find(id);
    return it == objects.end() ? nullptr : it->second.get();
}
SceneObjectPtr Document::objectPtr(ObjectId id) const {
    auto it = objects.find(id);
    return it == objects.end() ? nullptr : it->second;
}

std::vector<ObjectId> Document::children(ObjectId parent) const {
    std::vector<ObjectId> out;
    for (ObjectId id : order) {
        const SceneObject* o = object(id);
        if (o && o->parent == parent) out.push_back(id);
    }
    return out;
}

std::vector<ObjectId> Document::descendants(ObjectId id) const {
    std::vector<ObjectId> out, stack = children(id);
    while (!stack.empty()) {
        ObjectId c = stack.back();
        stack.pop_back();
        out.push_back(c);
        for (ObjectId g : children(c)) stack.push_back(g);
    }
    return out;
}

int Document::depth(ObjectId id) const {
    int d = 0;
    const SceneObject* o = object(id);
    while (o && o->parent != kNoObject && d < 64) { o = object(o->parent); ++d; }
    return d;
}

bool Document::effectivelyVisible(ObjectId id) const {
    const SceneObject* o = object(id);
    int guard = 0;
    while (o && guard++ < 64) {
        if (!o->visible) return false;
        if (o->parent == kNoObject) return true;
        o = object(o->parent);
    }
    return o != nullptr;
}

const Structure* Document::structure(ObjectId id) const {
    const SceneObject* o = object(id);
    if (!o) return nullptr;
    if (auto* s = o->as<StructureData>()) return s->structure.get();
    return nullptr;
}

std::vector<ObjectId> Document::objectsOfKind(ObjectKind k) const {
    std::vector<ObjectId> out;
    for (ObjectId id : order)
        if (const SceneObject* o = object(id); o && o->kind == k) out.push_back(id);
    return out;
}

ObjectId Document::firstOfKind(ObjectKind k) const {
    for (ObjectId id : order)
        if (const SceneObject* o = object(id); o && o->kind == k) return id;
    return kNoObject;
}

std::vector<ObjectId> Document::dependentsOf(ObjectId id) const {
    std::vector<ObjectId> out;
    for (ObjectId oid : order) {
        const SceneObject* o = object(oid);
        if (!o || oid == id) continue;
        bool dep = false;
        if (auto* p = o->as<PlaneData>()) dep = p->structure == id;
        else if (auto* u = o->as<UnitCellData>()) dep = u->structure == id;
        else if (auto* m = o->as<MeasurementData>())
            dep = std::any_of(m->refs.begin(), m->refs.end(), [id](const AtomRef& r) { return r.structure == id; });
        else if (auto* a = o->as<AnnotationData>()) dep = a->anchoredToAtom && a->atom.structure == id;
        else if (auto* n = o->as<NodalData>()) dep = n->orbital == id;
        if (dep) out.push_back(oid);
    }
    return out;
}

std::vector<ObjectId> Document::dependentsOfAtoms(ObjectId sid, const std::vector<AtomId>& atoms) const {
    std::unordered_set<AtomId> set(atoms.begin(), atoms.end());
    std::vector<ObjectId> out;
    for (ObjectId oid : order) {
        const SceneObject* o = object(oid);
        if (!o) continue;
        if (auto* m = o->as<MeasurementData>()) {
            for (const AtomRef& r : m->refs)
                if (r.structure == sid && set.count(r.atom)) { out.push_back(oid); break; }
        } else if (auto* a = o->as<AnnotationData>()) {
            if (a->anchoredToAtom && a->atom.structure == sid && set.count(a->atom.atom)) out.push_back(oid);
        }
    }
    return out;
}

void Document::putObject(SceneObjectPtr obj, int orderIndex) {
    if (!obj) return;
    ObjectId id = obj->id;
    nextObjectId = std::max(nextObjectId, id + 1);
    bool existed = objects.count(id) > 0;
    objects[id] = std::move(obj);
    if (!existed) {
        if (orderIndex < 0 || orderIndex > int(order.size())) order.push_back(id);
        else order.insert(order.begin() + orderIndex, id);
    }
}

void Document::eraseObject(ObjectId id) {
    objects.erase(id);
    order.erase(std::remove(order.begin(), order.end(), id), order.end());
}

Box3 Document::sceneBounds(bool visibleOnly) const {
    Box3 b;
    for (ObjectId id : order) {
        const SceneObject* o = object(id);
        if (!o || (visibleOnly && !effectivelyVisible(id))) continue;
        if (auto* s = o->as<StructureData>()) {
            if (s->structure) {
                for (const Atom& a : s->structure->atoms) b.add(a.pos, element(a.z).vdw * s->atomScale);
                if (s->structure->crystal) b.add(s->structure->bounds());
            }
        } else if (auto* orb = o->as<OrbitalData>()) {
            double e = (orb->extent > 0 ? orb->extent : 6.0 * orb->n * orb->n / std::max(orb->zEff, 0.1)) * kBohrInAngstrom * 0.75;
            b.add(Vec3{}, e);
        } else if (o->kind == ObjectKind::Nucleus) {
            b.add(Vec3{}, 3.0);
        }
    }
    return b;
}

} // namespace forma
