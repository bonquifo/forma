#include "SceneSnapshot.h"
#include "GpuInfo.h"
#include "core/Elements.h"
#include "science/Chemistry.h"
#include "science/Crystal.h"
#include "science/Geometry.h"
#include "science/Nucleus.h"
#include "science/Orbital.h"
#include <QHash>
#include <atomic>
#include <cmath>
#include <unordered_set>

namespace forma {

namespace {

std::atomic<uint64_t> g_stamp{1};

struct Ctx {
    const SnapshotInput& in;
    const Document& doc;
    SceneSnapshot& out;
    const ModelRevision* revision = nullptr;

    const SceneObject* object(ObjectId id) const {
        if (revision) {
            auto it = revision->objects.find(id);
            if (it != revision->objects.end()) return it->second.get();
        }
        auto o = in.overrides.find(id);
        if (o != in.overrides.end()) return o->second.get();
        return doc.object(id);
    }
    bool visible(ObjectId id) const {
        for (ObjectId cur = id; cur != kNoObject;) {
            const SceneObject* o = object(cur);
            if (!o || !o->visible) return false;
            cur = o->parent;
        }
        return true;
    }
    const Structure* structure(ObjectId id) const {
        const SceneObject* o = object(id);
        if (!o) return nullptr;
        const StructureData* sd = o->as<StructureData>();
        return sd ? sd->structure.get() : nullptr;
    }
    bool selectedObject(ObjectId id) const { return in.selection && in.selection->hasObject(id); }
};

uint32_t atomColor(const StructureData& sd, const Atom& a) {
    switch (sd.colors) {
    case ColorScheme::Cpk: return element(a.z).cpk;
    case ColorScheme::Uniform: return sd.uniformColor;
    case ColorScheme::PartialCharge:  // formal charge (FORMA does not compute partial charges)
        return a.charge > 0 ? 0x4F7BE8 : a.charge < 0 ? 0xE0524A : 0xB9BEC6;
    case ColorScheme::Studio:
    default: return studioColor(a.z);
    }
}

double atomRadius(const StructureData& sd, const Atom& a) {
    switch (sd.rep) {
    case Representation::SpaceFilling: return element(a.z).vdw * (sd.atomScale > 0.5 ? sd.atomScale : 1.0);
    case Representation::Sticks: return sd.bondRadius;
    case Representation::Wireframe: return sd.bondRadius * 0.4;
    default: return element(a.z).vdw * sd.atomScale;
    }
}

void line(SceneSnapshot& s, const Vec3& a, const Vec3& b, uint32_t rgb, double alpha, float width, uint32_t flags, float dash = 0, float gap = 0) {
    LineInstance l{};
    Vec3 pa = a - s.origin, pb = b - s.origin;
    l.ax = float(pa.x); l.ay = float(pa.y); l.az = float(pa.z); l.width = width;
    l.bx = float(pb.x); l.by = float(pb.y); l.bz = float(pb.z); l.dash = dash;
    l.color = packColor(rgb, alpha);
    l.gap = gap;
    l.flags = flags;
    s.lines.push_back(l);
}

/// Line drawn twice: faint where occluded, solid where visible (CAD style).
void cadLine(SceneSnapshot& s, const Vec3& a, const Vec3& b, uint32_t rgb, double alpha, float width, float dash = 0, float gap = 0) {
    line(s, a, b, rgb, alpha * 0.28, width * 0.85f, kLineHiddenPass, dash, gap);
    line(s, a, b, rgb, alpha, width, kLineDepthTest, dash, gap);
}

void boundsOfStructure(const Structure& st, const StructureData& sd, Box3& b) {
    for (const Atom& a : st.atoms) b.add(a.pos, atomRadius(sd, a));
    if (st.crystal) {
        Lattice SL = st.crystal->supercell();
        for (int i = 0; i < 8; ++i) b.add(SL.toCartesian({double(i & 1), double((i >> 1) & 1), double((i >> 2) & 1)}));
    }
}

} // namespace

std::vector<Vec3> planePolygon(const Document& doc, const PlaneData& p, const std::unordered_map<ObjectId, SceneObjectPtr>* ov) {
    const Structure* s = nullptr;
    if (ov) {
        auto it = ov->find(p.structure);
        if (it != ov->end()) if (auto* sd = it->second->as<StructureData>()) s = sd->structure.get();
    }
    if (!s) s = doc.structure(p.structure);
    Vec3 n = normalize(p.normal);
    double d = dot(n, p.anchor) + p.offset;
    if (!s) return {};
    if (s->crystal && p.extent != PlaneExtent::Viewport) {
        if (p.extent == PlaneExtent::UnitCell) {
            const Lattice& L = s->crystal->cell;
            int cx = s->crystal->rep[0] / 2, cy = s->crystal->rep[1] / 2, cz = s->crystal->rep[2] / 2;
            for (ObjectId id : doc.objectsOfKind(ObjectKind::UnitCell))
                if (auto* u = doc.object(id)->as<UnitCellData>(); u && u->structure == p.structure) { cx = u->cell[0]; cy = u->cell[1]; cz = u->cell[2]; }
            Vec3 o = L.toCartesian({double(cx), double(cy), double(cz)});
            return planeCellPolygon(o, L.vectorA(), L.vectorB(), L.vectorC(), n, d);
        }
        Lattice SL = s->crystal->supercell();
        return planeCellPolygon({0, 0, 0}, SL.vectorA(), SL.vectorB(), SL.vectorC(), n, d);
    }
    Box3 b = s->bounds(p.extent == PlaneExtent::Viewport ? 6.0 : 1.5);
    Vec3 sz = b.size();
    return planeCellPolygon(b.lo, {sz.x, 0, 0}, {0, sz.y, 0}, {0, 0, sz.z}, n, d);
}

SnapshotPtr buildSnapshot(const SnapshotInput& in) {
    auto snap = std::make_shared<SceneSnapshot>();
    SceneSnapshot& out = *snap;
    const Document& doc = *in.doc;
    Ctx C{in, doc, out};
    if (in.revisionOverride)
        for (const ModelRevision& r : doc.revisions)
            if (r.id == in.revisionOverride) C.revision = &r;
    out.stamp = g_stamp++;
    out.docRevision = doc.revision;
    out.render = doc.render;

    // ---------------------------------------------------------------- bounds & origin
    Box3 bounds;
    for (ObjectId id : doc.order) {
        const SceneObject* o = C.object(id);
        if (!o || !C.visible(id)) continue;
        if (auto* sd = o->as<StructureData>()) boundsOfStructure(*sd->structure, *sd, bounds);
        else if (auto* od = o->as<OrbitalData>()) {
            double R = geomcache::orbitalHalfWidth(od->n, od->l, od->zEff, od->extent) * kBohrInAngstrom;
            bounds.add({0, 0, 0}, R);
        } else if (auto* nd = o->as<NucleusData>()) {
            bounds.add({0, 0, 0}, nuclearRadiusFm(nd->a) + 1.0);
        } else if (auto* vd = o->as<VolumeData>()) {
            if (vd->grid) bounds.add(vd->grid->bounds());
        }
    }
    if (!bounds.valid()) bounds.add({0, 0, 0}, 5.0);
    out.bounds = bounds;
    out.origin = bounds.center();
    out.sceneRadius = std::max(1.0, bounds.radius());
    const Vec3 O = out.origin;
    auto rel = [&](const Vec3& p) { return p - O; };

    const Selection* sel = in.selection;
    const bool lightBg = doc.render.background == BackgroundPreset::Silver;

    // ---------------------------------------------------------------- planes first (highlight/clip state)
    for (ObjectId id : doc.order) {
        const SceneObject* o = C.object(id);
        if (!o || o->kind != ObjectKind::Plane) continue;
        const PlaneData& p = *o->as<PlaneData>();
        Vec3 n = normalize(p.normal);
        double d = dot(n, p.anchor) + p.offset;
        if (p.clip != ClipSide::None && !out.clipEnabled) {
            out.clipEnabled = true;
            out.clipNormal = p.clip == ClipSide::Positive ? n : -n;
            out.clipD = p.clip == ClipSide::Positive ? d : -d;
        }
        if (!C.visible(id)) continue;
        if (p.highlightSites && !out.highlightEnabled) {
            out.highlightEnabled = true;
            out.highlightNormal = n;
            out.highlightD = d;
            out.highlightTol = p.highlightTolerance;
            out.highlightColor = p.color;
        }
        if (!p.showPlane) continue;
        std::vector<Vec3> poly = planePolygon(doc, p, &in.overrides);
        if (poly.size() < 3) continue;
        bool selected = C.selectedObject(id);
        auto mesh = std::make_shared<Mesh>();
        for (const Vec3& v : poly) {
            mesh->positions.insert(mesh->positions.end(), {float(v.x), float(v.y), float(v.z)});
            mesh->normals.insert(mesh->normals.end(), {float(n.x), float(n.y), float(n.z)});
        }
        for (uint32_t i = 1; i + 1 < poly.size(); ++i) mesh->indices.insert(mesh->indices.end(), {0u, i, i + 1});
        MeshDraw md;
        md.mesh = mesh;
        md.color = p.color;
        md.opacity = p.opacity;
        md.roughness = 0.85;      // matte tinted sheet: no grey environment sheen over the plane colour
        md.metallic = 0.0;
        md.transparent = true;
        md.clip = false;
        md.emissive = 0.55;
        md.selected = selected;
        md.object = id;
        out.meshes.push_back(md);
        for (size_t i = 0; i < poly.size(); ++i)
            line(out, poly[i], poly[(i + 1) % poly.size()], p.color, selected ? 1.0 : 0.85, selected ? 2.0f : 1.4f, 0);
        out.planes.push_back({id, poly, n});
        // drag handle: midpoint of the edge farthest along a stable screen-agnostic direction
        Vec3 c{0, 0, 0};
        for (const Vec3& v : poly) c += v;
        c = c / double(poly.size());
        double best = -1e300;
        Vec3 h = poly[0];
        for (size_t i = 0; i < poly.size(); ++i) {
            Vec3 m = (poly[i] + poly[(i + 1) % poly.size()]) * 0.5;
            double score = dot(m - c, normalize(Vec3{1.0, -0.35, 0.55}));
            if (score > best) { best = score; h = m; }
        }
        if (!out.planeHandle || selected) out.planeHandle = PlaneHandle{id, h, n};
    }

    // ---------------------------------------------------------------- structures
    auto addStructure = [&](ObjectId id, const StructureData& sd, bool ghost, uint32_t ghostColor) {
        const Structure& st = *sd.structure;
        const bool objSel = !ghost && C.selectedObject(id);
        const uint32_t mat = packMaterial(sd.roughness, sd.metallic);
        auto& spheres = ghost ? out.ghostSpheres : out.spheres;
        auto& tubes = ghost ? out.ghostTubes : out.tubes;
        const bool hideAtoms = !sd.showAtoms || sd.rep == Representation::MolecularSurface || sd.rep == Representation::Wireframe;
        bool ribbonMode = sd.rep == Representation::Ribbon;
        std::vector<char> atomShown(st.atoms.size(), 1);
        if (ribbonMode) {
            QString why;
            auto rib = geomcache::ribbon(sd.structure, &why);
            if (rib && !rib->empty() && !ghost) {
                MeshDraw md;
                md.mesh = rib;
                md.color = 0x9BADFF;
                md.roughness = 0.45;
                md.object = id;
                md.selected = objSel;
                out.meshes.push_back(md);
                for (size_t i = 0; i < st.atoms.size(); ++i)
                    atomShown[i] = st.atoms[i].hetero && st.atoms[i].resName != QLatin1String("HOH") ? 1 : 0;
            } else {
                ribbonMode = false;  // no protein chain: fall back to ball-and-stick
            }
        }
        if (sd.rep == Representation::MolecularSurface && !ghost) {
            QString note;
            auto surf = geomcache::molecularSurface(sd.structure, &note);
            MeshDraw md;
            md.mesh = surf;
            md.color = lightBg ? 0xA9B4C6 : 0x8C9AB3;
            md.roughness = 0.55;
            md.opacity = 0.92;
            md.transparent = false;
            md.object = id;
            md.selected = objSel;
            out.meshes.push_back(md);
        }
        const uint32_t base = uint32_t(out.pickAtoms.size());
        if (!ghost) {
            for (const Atom& a : st.atoms) out.pickAtoms.push_back({id, a.id});
            out.atomCount += st.atoms.size();
            out.bondCount += st.bonds.size();
        }
        auto atomFlags = [&](const Atom& a) {
            uint32_t f = mat;
            if (ghost) f |= kFlagGhost;
            else {
                if (objSel || (sel && sel->hasAtom(id, a.id))) f |= kFlagSelected;
                if (in.hover.object == id && in.hover.atom == a.id) f |= kFlagHovered;
                if (st.crystal) f |= kFlagPlaneHighlight;
            }
            return f;
        };
        if (!hideAtoms) {
            for (size_t i = 0; i < st.atoms.size(); ++i) {
                if (!atomShown[i] && ribbonMode) continue;
                const Atom& a = st.atoms[i];
                Vec3 p = rel(a.pos);
                SphereInstance si{float(p.x), float(p.y), float(p.z), float(atomRadius(sd, a)),
                                  packColor(ghost ? ghostColor : atomColor(sd, a), ghost ? 0.32 : 1.0), atomFlags(a), base + uint32_t(i), 0};
                spheres.push_back(si);
            }
        }
        // display-only boundary images close the periodic cell visually
        QSet<qint64> imageKeys;
        auto keyOf = [](const Vec3& p) {
            qint64 x = qint64(std::llround(p.x * 200)), y = qint64(std::llround(p.y * 200)), z = qint64(std::llround(p.z * 200));
            return (x * 73856093LL) ^ (y * 19349663LL) ^ (z * 83492791LL);
        };
        std::vector<DisplayImage> images;
        if (st.crystal && st.crystal->periodic && sd.showBoundaryImages && !hideAtoms) {
            images = boundaryImages(st);
            for (const DisplayImage& im : images) imageKeys.insert(keyOf(im.pos));
        }
        // image spheres are added after the bonds: only copies that close a drawn bond are shown,
        // so corner images whose bonds all leave the supercell do not float unattached
        QSet<qint64> usedImageKeys;
        // bonds
        const bool drawTubes = sd.showBonds && (sd.rep == Representation::BallAndStick || sd.rep == Representation::Sticks || ribbonMode);
        const bool drawWire = sd.showBonds && sd.rep == Representation::Wireframe;
        const uint32_t bbase = uint32_t(out.pickBonds.size());
        if (!ghost) for (const Bond& b : st.bonds) out.pickBonds.push_back({id, b.id});
        if (drawTubes || drawWire) {
            for (size_t bi = 0; bi < st.bonds.size(); ++bi) {
                const Bond& b = st.bonds[bi];
                int ia = st.indexOf(b.a), ib = st.indexOf(b.b);
                if (ia < 0 || ib < 0) continue;
                if (ribbonMode && !(atomShown[ia] && atomShown[ib])) continue;
                const Atom &A = st.atoms[ia], &B = st.atoms[ib];
                Vec3 pa = A.pos, pb = st.bondEndB(b);
                std::vector<std::pair<Vec3, Vec3>> segs;
                if (b.periodic()) {
                    // draw only where the far end is a displayed boundary copy (forward or reverse)
                    if (imageKeys.contains(keyOf(pb))) { segs.push_back({pa, pb}); usedImageKeys.insert(keyOf(pb)); }
                    Vec3 shift = pb - B.pos;
                    Vec3 pa2 = A.pos - shift;
                    if (imageKeys.contains(keyOf(pa2))) { segs.push_back({pa2, B.pos}); usedImageKeys.insert(keyOf(pa2)); }
                    if (segs.empty()) continue;
                } else {
                    segs.push_back({pa, pb});
                }
                uint32_t f = mat | (ghost ? kFlagGhost : 0);
                if (!ghost) {
                    bool bs = objSel || (sel && (sel->hasBond(id, b.id) || (sel->hasAtom(id, A.id) && sel->hasAtom(id, B.id))));
                    if (bs) f |= kFlagSelected;
                    if (in.hover.object == id && in.hover.bond == b.id) f |= kFlagHovered;
                    if (st.crystal) f |= kFlagPlaneHighlight;
                }
                uint32_t ca = packColor(ghost ? ghostColor : atomColor(sd, A), ghost ? 0.32 : 1.0);
                uint32_t cb = packColor(ghost ? ghostColor : atomColor(sd, B), ghost ? 0.32 : 1.0);
                for (auto& [s0, s1] : segs) {
                    if (drawWire) {
                        Vec3 mid = (s0 + s1) * 0.5;
                        line(out, s0, mid, atomColor(sd, A), 1.0, 1.6f, kLineDepthTest);
                        line(out, mid, s1, atomColor(sd, B), 1.0, 1.6f, kLineDepthTest);
                        continue;
                    }
                    Vec3 r0 = rel(s0), r1 = rel(s1);
                    double rad = sd.rep == Representation::Sticks ? sd.bondRadius : sd.bondRadius;
                    TubeInstance t{float(r0.x), float(r0.y), float(r0.z), float(rad), float(r1.x), float(r1.y), float(r1.z), f, ca, cb, bbase + uint32_t(bi), 0};
                    tubes.push_back(t);
                }
            }
        }
        for (const DisplayImage& im : images) {
            if ((drawTubes || drawWire) && !usedImageKeys.contains(keyOf(im.pos))) continue;
            const Atom& a = st.atoms[im.atomIndex];
            Vec3 p = rel(im.pos);
            SphereInstance si{float(p.x), float(p.y), float(p.z), float(atomRadius(sd, a)),
                              packColor(ghost ? ghostColor : atomColor(sd, a), ghost ? 0.32 : 1.0), atomFlags(a) | kFlagImage, base + uint32_t(im.atomIndex), 0};
            spheres.push_back(si);
        }
    };

    for (ObjectId id : doc.order) {
        const SceneObject* o = C.object(id);
        if (!o || !C.visible(id)) continue;
        if (auto* sd = o->as<StructureData>()) addStructure(id, *sd, false, 0);
    }
    // ghost of another revision (compare)
    if (in.ghostRevision) {
        for (const ModelRevision& r : doc.revisions) {
            if (r.id != in.ghostRevision) continue;
            for (auto& [id, obj] : r.objects)
                if (auto* sd = obj->as<StructureData>()) addStructure(id, *sd, true, 0x9BADFF);
        }
    }

    if (in.referenceStructure) addStructure(in.referenceObject, *in.referenceStructure, true, 0xC3CBE6);

    // ---------------------------------------------------------------- unit cells, measurements, guides
    for (ObjectId id : doc.order) {
        const SceneObject* o = C.object(id);
        if (!o || !C.visible(id)) continue;
        const bool selected = C.selectedObject(id);
        if (auto* uc = o->as<UnitCellData>()) {
            const Structure* st = C.structure(uc->structure);
            if (!st || !st->crystal) continue;
            const Lattice& L = st->crystal->cell;
            Vec3 org = L.toCartesian({double(uc->cell[0]), double(uc->cell[1]), double(uc->cell[2])});
            Vec3 A = L.vectorA(), B = L.vectorB(), Cc = L.vectorC();
            Vec3 k[8];
            for (int i = 0; i < 8; ++i) k[i] = org + A * double(i & 1) + B * double((i >> 1) & 1) + Cc * double((i >> 2) & 1);
            const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
            float w = float(uc->lineWidth) * (selected ? 1.5f : 1.0f);
            for (auto& ed : e) cadLine(out, k[ed[0]], k[ed[1]], selected ? 0x9BADFF : uc->color, 0.95, w);
        } else if (auto* m = o->as<MeasurementData>()) {
            if (m->torsionEditor) continue;  // drawn by the torsion gizmo
            QString err;
            auto pts = resolveRefs(doc, m->refs, m->minimumImage, &err);
            if (!pts) continue;
            // refs may point at an overridden structure (preview)
            MeasureResult r = evaluateMeasurementWith(doc, *m, m->refs.empty() ? kNoObject : m->refs[0].structure,
                                                      m->refs.empty() ? nullptr : C.structure(m->refs[0].structure));
            uint32_t col = selected ? 0x9BADFF : (lightBg ? 0x2B3140 : 0xE9ECF2);
            const auto& P = *pts;
            for (size_t i = 0; i + 1 < P.size(); ++i) cadLine(out, P[i], P[i + 1], col, 0.95, selected ? 2.0f : 1.5f, 5.0f, 4.0f);
            Vec3 at = P.size() == 2 ? (P[0] + P[1]) * 0.5 : P.size() == 3 ? P[1] : (P[1] + P[2]) * 0.5;
            QString text = r.ok ? formatMeasurement(m->type, r) : QStringLiteral("undefined");
            if (m->constraint) text += QStringLiteral("  \u2192 %1").arg(m->target, 0, 'f', m->type == MeasureType::Distance ? 3 : 1);
            out.labels.push_back({LabelItem::Measurement, at, text, id, selected});
        } else if (auto* an = o->as<AnnotationData>()) {
            Vec3 at = an->point;
            if (an->anchoredToAtom)
                if (const Structure* st = C.structure(an->atom.structure))
                    if (const Atom* a = st->atom(an->atom.atom)) at = a->pos;
            out.labels.push_back({LabelItem::Note, at, an->text, id, selected});
        } else if (auto* ax = o->as<AxesData>()) {
            bool orbitalScene = doc.firstOfKind(ObjectKind::Orbital) != kNoObject;
            double L = ax->length > 0 ? ax->length : out.sceneRadius * (orbitalScene ? 0.92 : 0.55);
            Vec3 base = orbitalScene ? Vec3{0, 0, 0} : out.bounds.lo + Vec3{0, 0, 0};
            if (!orbitalScene) {
                if (const Structure* st = C.structure(doc.firstOfKind(ObjectKind::Structure)); st && st->crystal) base = {0, 0, 0};
            }
            const uint32_t cols[3] = {0xE0605A, 0x5DBB63, 0x5B8DEF};
            const char* names[3] = {"x", "y", "z"};
            for (int t = 0; t < 3; ++t) {
                Vec3 dir{t == 0 ? 1.0 : 0.0, t == 1 ? 1.0 : 0.0, t == 2 ? 1.0 : 0.0};
                Vec3 a0 = orbitalScene ? base - dir * L : base;
                line(out, a0, base + dir * L, orbitalScene ? 0xC9D2E8 : cols[t], orbitalScene ? 0.38 : 0.8, selected ? 1.8f : 1.1f,
                     kLineDepthTest);
                if (ax->labels) out.labels.push_back({LabelItem::Axis, base + dir * (L * 1.04), QString::fromLatin1(names[t]), id, selected});
            }
        }
    }

    // ---------------------------------------------------------------- torsion gizmo
    for (ObjectId id : doc.order) {
        const SceneObject* o = C.object(id);
        if (!o || !C.visible(id)) continue;
        const MeasurementData* m = o->as<MeasurementData>();
        if (!m || !m->torsionEditor || m->refs.size() != 4) continue;
        const Structure* st = C.structure(m->refs[0].structure);
        if (!st) continue;
        const Atom* A[4];
        bool ok = true;
        for (int i = 0; i < 4; ++i) { A[i] = st->atom(m->refs[i].atom); ok &= A[i] != nullptr; }
        if (!ok) continue;
        TorsionGizmo g;
        g.measurement = id;
        g.structure = m->refs[0].structure;
        for (int i = 0; i < 4; ++i) g.atoms[i] = m->refs[i].atom;
        g.center = (A[1]->pos + A[2]->pos) * 0.5;
        g.axis = normalize(A[2]->pos - A[1]->pos);
        g.radius = std::max(0.9, length(A[2]->pos - A[1]->pos) * 0.95);
        MeasureResult cur = measureDihedral(A[0]->pos, A[1]->pos, A[2]->pos, A[3]->pos);
        g.current = cur.ok ? cur.value : 0;
        g.original = g.current;
        Vec3 dRef = A[3]->pos;
        if (in.torsionReference && in.torsionReference->measurement == id) {
            g.original = in.torsionReference->original;
            g.preview = std::abs(wrapDegrees(g.current - g.original)) > 1e-9;
            dRef = in.torsionReference->originalD;
        }
        Vec3 w = dRef - A[2]->pos;
        g.u = normalize(w - g.axis * dot(w, g.axis));
        if (length2(g.u) < 1e-12) g.u = anyPerpendicular(g.axis);
        g.v = cross(g.axis, g.u);
        const bool selected = C.selectedObject(id);
        const uint32_t ringCol = 0x6F8CFF;
        const int seg = 72;
        auto ringPt = [&](double t) { return g.center + (g.u * std::cos(t) + g.v * std::sin(t)) * g.radius; };
        for (int i = 0; i < seg; ++i) line(out, ringPt(2 * kPi * i / seg), ringPt(2 * kPi * (i + 1) / seg), ringCol, selected ? 0.95 : 0.75, selected ? 2.2f : 1.6f, 0);
        // translucent disc
        auto disc = std::make_shared<Mesh>();
        disc->positions.insert(disc->positions.end(), {float(g.center.x), float(g.center.y), float(g.center.z)});
        disc->normals.insert(disc->normals.end(), {float(g.axis.x), float(g.axis.y), float(g.axis.z)});
        for (int i = 0; i <= seg; ++i) {
            Vec3 p = ringPt(2 * kPi * i / seg);
            disc->positions.insert(disc->positions.end(), {float(p.x), float(p.y), float(p.z)});
            disc->normals.insert(disc->normals.end(), {float(g.axis.x), float(g.axis.y), float(g.axis.z)});
            if (i < seg) disc->indices.insert(disc->indices.end(), {0u, uint32_t(i + 1), uint32_t(i + 2)});
        }
        MeshDraw md;
        md.mesh = disc;
        md.color = ringCol;
        md.opacity = selected ? 0.16 : 0.10;
        md.transparent = true;
        md.clip = false;
        md.emissive = 0.6;
        md.object = id;
        out.meshes.push_back(md);
        // dotted rotation axis
        line(out, g.center - g.axis * (g.radius * 1.45), g.center + g.axis * (g.radius * 1.45), ringCol, 0.85, 1.3f, 0, 3.0f, 3.0f);
        // emphasise the rotatable bond
        for (TubeInstance& t : out.tubes) {
            uint32_t pi = t.pick;
            if (pi < out.pickBonds.size() && out.pickBonds[pi].first == g.structure) {
                const Bond* b = st->findBond(g.atoms[1], g.atoms[2]);
                if (b && out.pickBonds[pi].second == b->id) {
                    t.flags |= kFlagEmphasis;
                    t.colorA = t.colorB = packColor(0x7D97FF);
                }
            }
        }
        // angle guides: dotted spokes to the current and original 4th-atom directions and the arc between them
        if (m->showReference) {
            double a0 = 0;  // original direction is u by construction
            Vec3 wc = A[3]->pos - A[2]->pos;
            Vec3 uc = normalize(wc - g.axis * dot(wc, g.axis));
            double a1 = std::atan2(dot(uc, g.v), dot(uc, g.u));
            line(out, g.center, ringPt(a0), 0xC8D1FF, 0.9, 1.2f, 0, 2.5f, 3.0f);
            line(out, g.center, ringPt(a1), ringCol, 0.95, 1.4f, 0, 2.5f, 3.0f);
            int steps = std::max(2, int(std::abs(a1 - a0) / (2 * kPi) * 72));
            for (int i = 0; i < steps; ++i) {
                double t0 = a0 + (a1 - a0) * i / steps, t1 = a0 + (a1 - a0) * (i + 1) / steps;
                Vec3 p0 = g.center + (g.u * std::cos(t0) + g.v * std::sin(t0)) * (g.radius * 0.62);
                Vec3 p1 = g.center + (g.u * std::cos(t1) + g.v * std::sin(t1)) * (g.radius * 0.62);
                line(out, p0, p1, 0xC8D1FF, 0.9, 1.2f, 0, 2.0f, 2.5f);
            }
        }
        out.labels.push_back({LabelItem::Torsion, g.center + (g.u * std::cos(kPi * 0.25) + g.v * std::sin(kPi * 0.25)) * g.radius,
                              QStringLiteral("%1\u00B0").arg(g.current, 0, 'f', 1), id, selected});
        out.torsion = g;
        break;
    }

    // ---------------------------------------------------------------- orbitals, nodal surfaces, volumes, nuclei
    for (ObjectId id : doc.order) {
        const SceneObject* o = C.object(id);
        if (!o || !C.visible(id)) continue;
        const bool selected = C.selectedObject(id);
        if (auto* od = o->as<OrbitalData>()) {
            out.unitsLabel = QStringLiteral("a\u2080");
            const int quality = in.quality;
            const RenderProfile prof = in.profile ? *in.profile : activeRenderProfile();   // caps scale with the GPU quality tier
            const int still = quality >= 2 ? 1 : 0;
            const int wanted = still ? int(std::lround(od->gridResolution * prof.stillGridScale)) : od->gridResolution;
            int res = std::clamp(wanted, 48, std::max(48, prof.orbitalGrid[still]));
            double half = geomcache::orbitalHalfWidth(od->n, od->l, od->zEff, od->extent);
            auto vol = geomcache::orbitalVolume(od->n, od->l, od->m, od->zEff, res, half);
            out.volumes.push_back({id, vol, od->isovalue});
            switch (od->rep) {
            case OrbitalRep::Volumetric:
            case OrbitalRep::Slice: {
                VolumeDraw vd;
                vd.volume = vol;
                vd.object = id;
                vd.iso = od->isovalue;
                vd.opacity = od->opacity;
                vd.positive = od->phasePositive;
                vd.negative = od->phaseNegative;
                vd.slice = od->rep == OrbitalRep::Slice;
                vd.sliceNormal = normalize(od->sliceNormal);
                vd.sliceOffset = od->sliceOffset * kBohrInAngstrom;
                out.volume = vd;
                if (od->rep == OrbitalRep::Volumetric) {
                    // reproducible |ψ|² probability samples add the fine grain of the density
                    int count = std::min(od->pointSamples, prof.grainPoints[still]);
                    auto smp = geomcache::orbitalSamples(od->n, od->l, od->m, od->zEff, count, od->seed);
                    for (size_t i = 0; i < smp->pos.size(); ++i) {
                        Vec3 p = rel(smp->pos[i] * kBohrInAngstrom);
                        uint32_t c = packColor(smp->sign[i] > 0 ? od->phasePositive : od->phaseNegative, 0.22 * od->opacity);
                        out.points.push_back({float(p.x), float(p.y), float(p.z), 1.6f, c, 0, 0, 0});
                    }
                }
                break;
            }
            case OrbitalRep::Isosurface: {
                for (int sign : {1, -1}) {
                    const double levels[2] = {od->isovalue, od->isovalue * 3.0};
                    for (int k = 0; k < 2; ++k) {
                        auto mesh = geomcache::orbitalIsosurface(od->n, od->l, od->m, od->zEff, std::min(res, prof.isoGrid), half, levels[k], sign);
                        if (mesh->empty()) continue;
                        MeshDraw md;
                        md.mesh = mesh;
                        md.color = sign > 0 ? od->phasePositive : od->phaseNegative;
                        md.opacity = k == 0 ? od->opacity * 0.55 : std::min(1.0, od->opacity * 1.1);
                        md.transparent = k == 0 ? true : od->opacity < 0.98;
                        md.roughness = 0.32;
                        md.rim = k == 0;
                        md.emissive = 0.12;
                        md.object = id;
                        md.selected = selected;
                        out.meshes.push_back(md);
                    }
                }
                break;
            }
            case OrbitalRep::PointCloud: {
                int count = std::min(od->pointSamples, prof.cloudPoints[still]);
                auto smp = geomcache::orbitalSamples(od->n, od->l, od->m, od->zEff, count, od->seed);
                for (size_t i = 0; i < smp->pos.size(); ++i) {
                    Vec3 p = rel(smp->pos[i] * kBohrInAngstrom);
                    uint32_t c = packColor(smp->sign[i] > 0 ? od->phasePositive : od->phaseNegative, 0.55 * od->opacity);
                    out.points.push_back({float(p.x), float(p.y), float(p.z), 2.2f, c, 0, 0, 0});
                }
                break;
            }
            }
            // nucleus marker (schematic point)
            out.spheres.push_back({float(-O.x), float(-O.y), float(-O.z), 0.06f, packColor(0xFFF3E0), packMaterial(0.3, 0.0) | kFlagNoClip,
                                   uint32_t(out.pickAtoms.size()), 0});
            out.pickAtoms.push_back({id, kNoAtom});
            out.atomCount += 1;
        } else if (auto* nd = o->as<NodalData>()) {
            const SceneObject* orbObj = C.object(nd->orbital);
            const OrbitalData* od = orbObj ? orbObj->as<OrbitalData>() : nullptr;
            if (!od || !od->showNodes) continue;
            double R = geomcache::orbitalHalfWidth(od->n, od->l, od->zEff, od->extent) * kBohrInAngstrom * 0.92;
            for (const NodalSurface& ns : nodalSurfaces({od->n, od->l, od->m}, od->zEff)) {
                if (ns.type == NodalSurface::Plane && od->showNodalPlanes) {
                    Vec3 n = ns.normal, u = anyPerpendicular(n), v = cross(n, u);
                    // align square edges with coordinate axes where possible
                    if (std::abs(n.z) < 0.9) { u = normalize(cross(n, Vec3{0, 0, 1})); v = cross(n, u); }
                    Vec3 c[4] = {(u + v) * R, (v - u) * R, (-u - v) * R, (u - v) * R};
                    auto mesh = std::make_shared<Mesh>();
                    for (const Vec3& p : c) {
                        mesh->positions.insert(mesh->positions.end(), {float(p.x), float(p.y), float(p.z)});
                        mesh->normals.insert(mesh->normals.end(), {float(n.x), float(n.y), float(n.z)});
                    }
                    mesh->indices = {0, 1, 2, 0, 2, 3};
                    MeshDraw md;
                    md.mesh = mesh;
                    md.color = 0xC6CEE6;
                    md.opacity = selected ? 0.13 : 0.075;
                    md.transparent = true;
                    md.clip = false;
                    md.emissive = 0.5;
                    md.object = id;
                    out.meshes.push_back(md);
                    for (int i = 0; i < 4; ++i) line(out, c[i], c[(i + 1) % 4], 0xD5DBEE, selected ? 0.85 : 0.55, selected ? 1.6f : 1.1f, 0);
                } else if (ns.type == NodalSurface::Cone && od->showNodalPlanes) {
                    MeshDraw md;
                    md.mesh = geomcache::coneMesh(ns.param, R * std::cos(ns.param));
                    md.color = 0xC6CEE6;
                    md.opacity = 0.07;
                    md.transparent = true;
                    md.clip = false;
                    md.rim = true;
                    md.emissive = 0.4;
                    md.object = id;
                    out.meshes.push_back(md);
                } else if (ns.type == NodalSurface::Sphere && od->showRadialNodes) {
                    MeshDraw md;
                    md.mesh = geomcache::sphereMesh();
                    md.scale = ns.param * kBohrInAngstrom;
                    md.color = 0xC6CEE6;
                    md.opacity = 0.08;
                    md.transparent = true;
                    md.clip = false;
                    md.rim = true;
                    md.emissive = 0.4;
                    md.object = id;
                    out.meshes.push_back(md);
                    out.labels.push_back({LabelItem::Info, Vec3{0, 0, ns.param * kBohrInAngstrom},
                                          QStringLiteral("r = %1 a\u2080").arg(ns.param, 0, 'f', 2), id, selected});
                }
            }
            if (od->showNodalLines) {
                // nodal lines: where two angular nodal planes intersect (ψ = 0 along the whole line)
                std::vector<Vec3> pn;
                for (const NodalSurface& ns : nodalSurfaces({od->n, od->l, od->m}, od->zEff))
                    if (ns.type == NodalSurface::Plane) pn.push_back(ns.normal);
                for (size_t i = 0; i < pn.size(); ++i)
                    for (size_t j = i + 1; j < pn.size(); ++j) {
                        Vec3 d = cross(pn[i], pn[j]);
                        if (length2(d) < 1e-9) continue;
                        d = normalize(d);
                        line(out, d * (-R), d * R, 0xF0F2F5, 0.9, 1.6f, 0, 5.0f, 3.0f);
                    }
            }
        } else if (auto* vd = o->as<VolumeData>()) {
            if (!vd->grid) continue;
            for (int sign : {1, -1}) {
                if (sign < 0 && !vd->signedData) continue;
                auto mesh = std::make_shared<Mesh>(extractIsosurface(*vd->grid, float(sign * vd->isovalue)));
                if (mesh->empty()) continue;
                MeshDraw md;
                md.mesh = mesh;
                md.color = sign > 0 ? vd->positive : vd->negative;
                md.opacity = vd->opacity;
                md.transparent = vd->opacity < 0.98;
                md.roughness = 0.35;
                md.object = id;
                md.selected = selected;
                out.meshes.push_back(md);
            }
        } else if (auto* nu = o->as<NucleusData>()) {
            out.unitsLabel = QStringLiteral("fm");
            auto nucleons = packNucleus(nu->z, nu->a);
            for (const Nucleon& n : nucleons) {
                Vec3 p = rel(n.pos);
                out.spheres.push_back({float(p.x), float(p.y), float(p.z), 0.84f, packColor(n.proton ? 0xD9785B : 0x8E9BB4),
                                       packMaterial(0.42, 0.0) | (selected ? kFlagSelected : 0u), uint32_t(out.pickAtoms.size()), 0});
                out.pickAtoms.push_back({id, kNoAtom});
            }
        }
    }

    // ---------------------------------------------------------------- environment
    out.showGround = doc.render.background != BackgroundPreset::Midnight;
    out.showGrid = doc.render.showGrid && doc.render.background == BackgroundPreset::Graphite;
    out.shadows = doc.render.groundShadow;
    double gap = lightBg ? std::max(1.6, out.sceneRadius * 0.22) : out.sceneRadius * 0.02;
    out.groundZ = bounds.lo.z - gap;
    return snap;
}

} // namespace forma
