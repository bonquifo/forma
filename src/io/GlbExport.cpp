#include "GlbExport.h"
#include "core/Elements.h"
#include "science/Crystal.h"
#include "science/Orbital.h"
#include "science/Surface.h"
#include "science/Volume.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstring>
#include <map>

namespace forma {

namespace {

struct Prim {
    std::vector<float> pos, nrm;
    std::vector<uint32_t> idx;
    int mode = 4;  // TRIANGLES; 1 = LINES
};

struct MaterialKey {
    uint32_t color;
    float alpha, roughness, metallic;
    bool operator<(const MaterialKey& o) const {
        return std::tie(color, alpha, roughness, metallic) < std::tie(o.color, o.alpha, o.roughness, o.metallic);
    }
};

inline void pushV(std::vector<float>& v, const Vec3& p) {
    // FORMA Z-up -> glTF Y-up: (x, y, z) -> (x, z, -y)
    v.push_back(float(p.x));
    v.push_back(float(p.z));
    v.push_back(float(-p.y));
}

class Builder {
public:
    std::map<MaterialKey, Prim> tris;
    std::map<MaterialKey, Prim> lines;
    QString nameFor;

    Prim& tri(uint32_t c, float a = 1, float r = 0.4f, float m = 0) { return tris[{c, a, r, m}]; }

    void sphere(const Mesh& unit, const Vec3& c, double r, Prim& p) {
        uint32_t base = uint32_t(p.pos.size() / 3);
        for (size_t i = 0; i < unit.positions.size(); i += 3) {
            Vec3 n{unit.positions[i], unit.positions[i + 1], unit.positions[i + 2]};
            pushV(p.pos, c + n * r);
            pushV(p.nrm, n);
        }
        for (uint32_t ix : unit.indices) p.idx.push_back(base + ix);
    }
    void cylinder(const Vec3& a, const Vec3& b, double r, int seg, Prim& p) {
        Vec3 axis = b - a;
        double len = length(axis);
        if (len < 1e-9) return;
        Vec3 w = axis / len;
        Vec3 u = anyPerpendicular(w), v = cross(w, u);
        uint32_t base = uint32_t(p.pos.size() / 3);
        for (int s = 0; s < seg; ++s) {
            double t = 2 * kPi * s / seg;
            Vec3 n = u * std::cos(t) + v * std::sin(t);
            pushV(p.pos, a + n * r); pushV(p.nrm, n);
            pushV(p.pos, b + n * r); pushV(p.nrm, n);
        }
        for (int s = 0; s < seg; ++s) {
            uint32_t i0 = base + 2 * s, i1 = base + 2 * ((s + 1) % seg);
            p.idx.insert(p.idx.end(), {i0, i1, i0 + 1, i1, i1 + 1, i0 + 1});
        }
    }
    void mesh(const Mesh& m, double scale, Prim& p, bool flip = false) {
        uint32_t base = uint32_t(p.pos.size() / 3);
        for (size_t i = 0; i < m.positions.size(); i += 3) {
            pushV(p.pos, Vec3{m.positions[i], m.positions[i + 1], m.positions[i + 2]} * scale);
            Vec3 n{m.normals[i], m.normals[i + 1], m.normals[i + 2]};
            pushV(p.nrm, flip ? -n : n);
        }
        for (size_t i = 0; i < m.indices.size(); i += 3) {
            if (flip) p.idx.insert(p.idx.end(), {base + m.indices[i], base + m.indices[i + 2], base + m.indices[i + 1]});
            else p.idx.insert(p.idx.end(), {base + m.indices[i], base + m.indices[i + 1], base + m.indices[i + 2]});
        }
    }
    void line(const Vec3& a, const Vec3& b, uint32_t color) {
        Prim& p = lines[{color, 1, 1, 0}];
        p.mode = 1;
        uint32_t base = uint32_t(p.pos.size() / 3);
        pushV(p.pos, a); pushV(p.pos, b);
        pushV(p.nrm, {0, 0, 1}); pushV(p.nrm, {0, 0, 1});
        p.idx.insert(p.idx.end(), {base, base + 1});
    }
    void quad(const std::vector<Vec3>& poly, const Vec3& n, Prim& p) {
        if (poly.size() < 3) return;
        uint32_t base = uint32_t(p.pos.size() / 3);
        for (const Vec3& v : poly) { pushV(p.pos, v); pushV(p.nrm, n); }
        for (uint32_t i = 1; i + 1 < poly.size(); ++i) p.idx.insert(p.idx.end(), {base, base + i, base + i + 1});
    }
};

float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

} // namespace

GlbResult exportGlb(const Document& doc, const GlbOptions& opt) {
    GlbResult res;
    Builder B;
    size_t totalAtoms = 0;
    for (ObjectId id : doc.objectsOfKind(ObjectKind::Structure))
        if (const Structure* s = doc.structure(id)) totalAtoms += s->atoms.size();
    if (totalAtoms > 400000) {
        res.error = QStringLiteral("GLB export is limited to 400,000 atoms (scene has %L1); export coordinates as PDB, XYZ or CIF instead").arg(totalAtoms);
        return res;
    }
    int detail = opt.sphereDetail >= 0 ? opt.sphereDetail : (totalAtoms > 50000 ? 0 : totalAtoms > 5000 ? 1 : 2);
    Mesh unit = icosphere(detail);

    for (ObjectId id : doc.order) {
        const SceneObject* o = doc.object(id);
        if (!o || (opt.visibleOnly && !doc.effectivelyVisible(id))) continue;
        if (const auto* sd = o->as<StructureData>()) {
            const Structure& s = *sd->structure;
            if (sd->rep == Representation::MolecularSurface) {
                QString note;
                Mesh m = gaussianSurface(s, 0.45, 2.0, &note);
                B.mesh(m, 1.0, B.tri(0xB8C0CC, 1, 0.5f));
                res.warnings << note;
                continue;
            }
            if (sd->rep == Representation::Ribbon) {
                QString why;
                Mesh m = proteinRibbon(s, &why);
                if (!m.empty()) B.mesh(m, 1.0, B.tri(0x9BADFF, 1, 0.45f));
                else res.warnings << why;
            }
            bool sticks = sd->rep == Representation::Sticks || sd->rep == Representation::Wireframe;
            if (sd->showAtoms && sd->rep != Representation::Ribbon) {
                for (const Atom& a : s.atoms) {
                    double r = sd->rep == Representation::SpaceFilling ? element(a.z).vdw : (sticks ? sd->bondRadius : element(a.z).vdw * sd->atomScale);
                    uint32_t c = sd->colors == ColorScheme::Uniform ? sd->uniformColor : (sd->colors == ColorScheme::Cpk ? element(a.z).cpk : studioColor(a.z));
                    B.sphere(unit, a.pos, r, B.tri(c, 1, float(sd->roughness), float(sd->metallic)));
                }
            }
            if (sd->showBonds && sd->rep != Representation::SpaceFilling && sd->rep != Representation::Ribbon) {
                for (const Bond& b : s.bonds) {
                    const Atom* a0 = s.atom(b.a);
                    const Atom* a1 = s.atom(b.b);
                    if (!a0 || !a1) continue;
                    Vec3 pa = a0->pos, pb = s.bondEndB(b);
                    if (b.periodic()) pb = pa + (pb - pa) * 0.5;  // half-bond to the cell boundary
                    Vec3 mid = b.periodic() ? pb : (pa + pb) * 0.5;
                    double r = sd->rep == Representation::Wireframe ? sd->bondRadius * 0.35 : sd->bondRadius;
                    auto col = [&](int z) { return sd->colors == ColorScheme::Uniform ? sd->uniformColor : studioColor(z); };
                    B.cylinder(pa, mid, r, opt.cylinderSegments, B.tri(col(a0->z), 1, float(sd->roughness), float(sd->metallic)));
                    if (!b.periodic()) B.cylinder(mid, pb, r, opt.cylinderSegments, B.tri(col(a1->z), 1, float(sd->roughness), float(sd->metallic)));
                }
            }
        } else if (const auto* uc = o->as<UnitCellData>()) {
            const Structure* s = doc.structure(uc->structure);
            if (!s || !s->crystal) continue;
            const Lattice& L = s->crystal->cell;
            Vec3 org = L.toCartesian({double(uc->cell[0]), double(uc->cell[1]), double(uc->cell[2])});
            Vec3 A = L.vectorA(), Bv = L.vectorB(), C = L.vectorC();
            Vec3 corners[8];
            for (int i = 0; i < 8; ++i) corners[i] = org + A * double(i & 1) + Bv * double((i >> 1) & 1) + C * double((i >> 2) & 1);
            const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
            for (auto& ed : e) B.line(corners[ed[0]], corners[ed[1]], uc->color);
        } else if (const auto* pl = o->as<PlaneData>()) {
            const Structure* s = doc.structure(pl->structure);
            if (!s || !pl->showPlane) continue;
            Vec3 n = pl->normal;
            double d = dot(n, pl->anchor) + pl->offset;
            std::vector<Vec3> poly;
            if (s->crystal) {
                Lattice SL = s->crystal->supercell();
                poly = planeCellPolygon({0, 0, 0}, SL.vectorA(), SL.vectorB(), SL.vectorC(), n, d);
            } else {
                Box3 b = s->bounds(1.0);
                Vec3 sz = b.size();
                poly = planeCellPolygon(b.lo, {sz.x, 0, 0}, {0, sz.y, 0}, {0, 0, sz.z}, n, d);
            }
            Prim& p = B.tri(pl->color, float(pl->opacity), 0.6f);
            B.quad(poly, n, p);
            std::vector<Vec3> back(poly.rbegin(), poly.rend());
            B.quad(back, -n, p);
        } else if (const auto* od = o->as<OrbitalData>()) {
            OrbitalId oid{od->n, od->l, od->m};
            double half = od->extent > 0 ? od->extent : enclosingRadius(od->n, od->l, od->zEff, 0.999) * 1.05;
            int N = std::clamp(od->gridResolution, 48, 200);
            OrbitalGrid g = evaluateGrid(oid, od->zEff, N, half);
            VolumeGrid vg;
            vg.n[0] = vg.n[1] = vg.n[2] = g.n;
            // OrbitalGrid stores x fastest; VolumeGrid expects k fastest -> map (i=z, j=y, k=x) with axes swapped
            vg.origin = Vec3{-half, -half, -half} * kBohrInAngstrom;
            vg.axis[0] = {0, 0, g.step * kBohrInAngstrom};
            vg.axis[1] = {0, g.step * kBohrInAngstrom, 0};
            vg.axis[2] = {g.step * kBohrInAngstrom, 0, 0};
            vg.values = g.psi;
            double iso = opt.orbitalIsovalue > 0 ? opt.orbitalIsovalue : od->isovalue;
            Mesh pos = extractIsosurface(vg, float(iso));
            Mesh neg = extractIsosurface(vg, float(-iso));
            float a = float(std::clamp(od->opacity, 0.05, 1.0));
            B.mesh(pos, 1.0, B.tri(od->phasePositive, a, 0.35f));
            B.mesh(neg, 1.0, B.tri(od->phaseNegative, a, 0.35f));
            res.warnings << QStringLiteral("%1 exported as signed isosurfaces at |\u03C8| = %2 a\u2080\u207B\u00B3\u141F\u00B2; volumetric shading is not representable in glTF")
                                .arg(orbitalLabel(oid)).arg(iso);
        } else if (const auto* vd = o->as<VolumeData>()) {
            if (!vd->grid) continue;
            Mesh pos = extractIsosurface(*vd->grid, float(vd->isovalue));
            B.mesh(pos, 1.0, B.tri(vd->positive, float(vd->opacity), 0.35f));
            if (vd->signedData) {
                Mesh neg = extractIsosurface(*vd->grid, float(-vd->isovalue));
                B.mesh(neg, 1.0, B.tri(vd->negative, float(vd->opacity), 0.35f));
            }
        }
    }

    // ---- serialise --------------------------------------------------------
    QByteArray bin;
    QJsonArray bufferViews, accessors, meshes, nodes, materials, sceneNodes;
    auto align4 = [&] { while (bin.size() % 4) bin.append('\0'); };
    auto addView = [&](const void* data, size_t bytes, int target) {
        align4();
        QJsonObject v{{"buffer", 0}, {"byteOffset", int(bin.size())}, {"byteLength", qint64(bytes)}, {"target", target}};
        bin.append(static_cast<const char*>(data), qsizetype(bytes));
        bufferViews.append(v);
        return int(bufferViews.size() - 1);
    };
    std::map<MaterialKey, int> matIndex;
    auto material = [&](const MaterialKey& k, bool unlit) {
        auto it = matIndex.find(k);
        if (it != matIndex.end()) return it->second;
        float r = srgbToLinear(((k.color >> 16) & 255) / 255.f), g = srgbToLinear(((k.color >> 8) & 255) / 255.f),
              b = srgbToLinear((k.color & 255) / 255.f);
        QJsonObject pbr{{"baseColorFactor", QJsonArray{r, g, b, k.alpha}}, {"metallicFactor", k.metallic}, {"roughnessFactor", k.roughness}};
        QJsonObject m{{"pbrMetallicRoughness", pbr}, {"doubleSided", k.alpha < 1.0f}};
        if (k.alpha < 1.0f) m["alphaMode"] = "BLEND";
        if (unlit) m["extensions"] = QJsonObject{{"KHR_materials_unlit", QJsonObject{}}};
        materials.append(m);
        int idx = int(materials.size() - 1);
        matIndex[k] = idx;
        return idx;
    };
    bool usedUnlit = false;
    auto emitPrim = [&](const MaterialKey& k, const Prim& p) {
        if (p.idx.empty()) return;
        size_t nv = p.pos.size() / 3;
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (size_t i = 0; i < nv; ++i)
            for (int t = 0; t < 3; ++t) { lo[t] = std::min(lo[t], p.pos[i * 3 + t]); hi[t] = std::max(hi[t], p.pos[i * 3 + t]); }
        int vp = addView(p.pos.data(), p.pos.size() * 4, 34962);
        int vn = addView(p.nrm.data(), p.nrm.size() * 4, 34962);
        int vi = addView(p.idx.data(), p.idx.size() * 4, 34963);
        accessors.append(QJsonObject{{"bufferView", vp}, {"componentType", 5126}, {"count", qint64(nv)}, {"type", "VEC3"},
                                     {"min", QJsonArray{lo[0], lo[1], lo[2]}}, {"max", QJsonArray{hi[0], hi[1], hi[2]}}});
        int ap = int(accessors.size() - 1);
        accessors.append(QJsonObject{{"bufferView", vn}, {"componentType", 5126}, {"count", qint64(nv)}, {"type", "VEC3"}});
        int an = int(accessors.size() - 1);
        accessors.append(QJsonObject{{"bufferView", vi}, {"componentType", 5125}, {"count", qint64(p.idx.size())}, {"type", "SCALAR"}});
        int ai = int(accessors.size() - 1);
        bool unlit = p.mode == 1;
        usedUnlit |= unlit;
        QJsonObject attrs{{"POSITION", ap}};
        if (!unlit) attrs["NORMAL"] = an;
        QJsonObject prim{{"attributes", attrs}, {"indices", ai}, {"material", material(k, unlit)}, {"mode", p.mode}};
        meshes.append(QJsonObject{{"primitives", QJsonArray{prim}}});
        nodes.append(QJsonObject{{"mesh", int(meshes.size() - 1)}});
        sceneNodes.append(int(nodes.size() - 1));
        res.triangles += p.mode == 4 ? p.idx.size() / 3 : 0;
    };
    // opaque first, then transparent (viewers sort poorly)
    for (auto& [k, p] : B.tris) if (k.alpha >= 1.0f) emitPrim(k, p);
    for (auto& [k, p] : B.tris) if (k.alpha < 1.0f) emitPrim(k, p);
    for (auto& [k, p] : B.lines) emitPrim(k, p);
    if (meshes.isEmpty()) {
        res.error = QStringLiteral("Nothing visible to export");
        return res;
    }
    res.meshes = int(meshes.size());
    align4();
    QJsonObject root{
        {"asset", QJsonObject{{"version", "2.0"}, {"generator", QStringLiteral("FORMA %1").arg(FORMA_VERSION)},
                              {"extras", QJsonObject{{"units", "angstrom"}, {"title", doc.title}, {"upAxis", "FORMA +Z mapped to glTF +Y"}}}}},
        {"scene", 0},
        {"scenes", QJsonArray{QJsonObject{{"name", doc.title}, {"nodes", sceneNodes}}}},
        {"nodes", nodes},
        {"meshes", meshes},
        {"materials", materials},
        {"accessors", accessors},
        {"bufferViews", bufferViews},
        {"buffers", QJsonArray{QJsonObject{{"byteLength", int(bin.size())}}}},
    };
    if (usedUnlit) root["extensionsUsed"] = QJsonArray{"KHR_materials_unlit"};
    QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    while (json.size() % 4) json.append(' ');
    auto u32 = [](QByteArray& b, uint32_t v) { char c[4]; std::memcpy(c, &v, 4); b.append(c, 4); };
    QByteArray out;
    uint32_t total = 12 + 8 + uint32_t(json.size()) + 8 + uint32_t(bin.size());
    u32(out, 0x46546C67u);  // "glTF"
    u32(out, 2);
    u32(out, total);
    u32(out, uint32_t(json.size()));
    u32(out, 0x4E4F534Au);  // "JSON"
    out.append(json);
    u32(out, uint32_t(bin.size()));
    u32(out, 0x004E4942u);  // "BIN\0"
    out.append(bin);
    res.data = out;
    res.warnings.prepend(QStringLiteral("glTF units are \u00C5 (1 unit = 1 \u00C5); measurements, constraints and annotations are not exported"));
    return res;
}

} // namespace forma
