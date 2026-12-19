#include "Samples.h"
#include "Chemistry.h"
#include "Crystal.h"
#include "Geometry.h"
#include "Orbital.h"
#include "core/Elements.h"
#include "io/Formats.h"
#include <QFile>
#include <QJsonArray>

namespace forma {

namespace {

ObjectId add(Document& d, ObjectId parent, const QString& name, ObjectKind kind, ObjectPayload data, bool visible = true) {
    auto o = std::make_shared<SceneObject>();
    o->id = d.allocateId();
    o->parent = parent;
    o->name = name;
    o->kind = kind;
    o->visible = visible;
    o->data = std::move(data);
    d.putObject(o);
    return o->id;
}

/// Rotate a molecule so its principal axes align with x (longest), y, z and centre it at the origin.
void alignPrincipal(Structure& s) {
    Vec3 c = s.centroid();
    double cov[3][3] = {};
    for (const Atom& a : s.atoms) {
        Vec3 p = a.pos - c;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) cov[i][j] += p[i] * p[j];
    }
    // Jacobi eigen-decomposition (3x3 symmetric)
    double V[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int sweep = 0; sweep < 50; ++sweep) {
        int p = 0, q = 1;
        double mx = std::abs(cov[0][1]);
        if (std::abs(cov[0][2]) > mx) { p = 0; q = 2; mx = std::abs(cov[0][2]); }
        if (std::abs(cov[1][2]) > mx) { p = 1; q = 2; mx = std::abs(cov[1][2]); }
        if (mx < 1e-12) break;
        double th = 0.5 * std::atan2(2 * cov[p][q], cov[q][q] - cov[p][p]);
        double cs = std::cos(th), sn = std::sin(th);
        for (int k = 0; k < 3; ++k) {
            double a = cov[k][p], b = cov[k][q];
            cov[k][p] = cs * a - sn * b;
            cov[k][q] = sn * a + cs * b;
        }
        for (int k = 0; k < 3; ++k) {
            double a = cov[p][k], b = cov[q][k];
            cov[p][k] = cs * a - sn * b;
            cov[q][k] = sn * a + cs * b;
        }
        for (int k = 0; k < 3; ++k) {
            double a = V[k][p], b = V[k][q];
            V[k][p] = cs * a - sn * b;
            V[k][q] = sn * a + cs * b;
        }
    }
    int order[3] = {0, 1, 2};
    std::sort(order, order + 3, [&](int a, int b) { return cov[a][a] > cov[b][b]; });
    Vec3 ax[3];
    for (int i = 0; i < 3; ++i) ax[i] = Vec3{V[0][order[i]], V[1][order[i]], V[2][order[i]]};
    if (dot(cross(ax[0], ax[1]), ax[2]) < 0) ax[2] = -ax[2];
    for (Atom& a : s.atoms) {
        Vec3 p = a.pos - c;
        a.pos = {dot(p, ax[0]), dot(p, ax[1]), dot(p, ax[2])};
    }
    s.finalize();
}

SavedView view(Document& d, const QString& name, const QString& subtitle, const Camera& cam) {
    SavedView v;
    v.id = d.nextViewId++;
    v.name = name;
    v.subtitle = subtitle;
    v.camera = cam;
    v.render = d.render;
    for (auto& [id, o] : d.objects) v.visibility[id] = o->visible;
    for (auto& [id, o] : d.objects)
        if (auto* p = o->as<PlaneData>()) v.clipSides[id] = int(p->clip);
    return v;
}

Camera cam(Vec3 target, double dist, double yaw, double pitch, bool ortho = false, double fov = 30) {
    Camera c;
    c.target = target;
    c.distance = dist;
    c.yaw = yaw;
    c.pitch = pitch;
    c.orthographic = ortho;
    c.fovY = fov;
    return c;
}

} // namespace

QByteArray readSampleResource(const QString& name) {
    QFile f(QStringLiteral(":/samples/") + name);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

QList<SampleInfo> sampleCatalog() {
    const QString own = QStringLiteral("Generated for FORMA (CC0-1.0)");
    return {
        {"silicon", "Silicon study", "Diamond cubic supercell \u00B7 (111) section", "Launch scenes", own},
        {"conformer", "Conformer study", "Biaryl torsion \u00B7 C\u2081\u2084H\u2081\u2084N\u2082O\u2082", "Launch scenes", own + QStringLiteral("; RDKit ETKDGv3 + MMFF94 geometry")},
        {"orbital", "Orbital study", "Hydrogen 3d\u2093\u1D67 wavefunction", "Launch scenes", QStringLiteral("Analytical hydrogenic solution")},
        {"orbital-3pz", "Hydrogen 3p\u1D69", "Radial and angular nodes", "Atoms", QStringLiteral("Analytical hydrogenic solution")},
        {"ethanol", "Ethanol", "C\u2082H\u2086O \u00B7 explicit hydrogens", "Molecules", own},
        {"ethanol-xyz", "Ethanol (XYZ)", "Inferred connectivity exercise", "Molecules", own},
        {"biphenyl", "Biphenyl", "C\u2081\u2082H\u2081\u2080", "Molecules", own},
        {"cyclohexane", "Cyclohexane", "Ring torsion (blocked) exercise", "Molecules", own},
        {"alanine", "L-Alanine", "Stereocentre (S)", "Molecules", own},
        {"crambin", "Crambin (1CRN)", "Protein ribbon", "Molecules", QStringLiteral("RCSB PDB 1CRN, Teeter & Hendrickson (1984); PDB data CC0-1.0")},
        {"salt", "Sodium chloride", "Rock salt 5\u00D75\u00D75 \u00B7 Na\u2085\u2080\u2080Cl\u2085\u2080\u2080", "Crystals", own},
        {"silicon-cif", "Silicon (CIF)", "Fd-3m from CIF, 8 sites", "Crystals", own},
        {"triclinic", "Triclinic test cell", "Skewed P1 cell", "Crystals", own},
        {"nucleus", "Silicon-28 nucleus", "Schematic: 14 p, 14 n", "Atoms", QStringLiteral("Schematic illustration")},
    };
}

std::unique_ptr<Document> documentForStructure(std::shared_ptr<Structure> s, const QString& title) {
    auto d = std::make_unique<Document>();
    d->title = title;
    d->sceneKind = s->crystal ? QStringLiteral("crystal") : QStringLiteral("molecule");
    ObjectId root = add(*d, kNoObject, s->crystal ? s->name : QStringLiteral("Model"), ObjectKind::Group, GroupData{QStringLiteral("model")});
    StructureData sd;
    sd.structure = s;
    if (s->kind == StructureKind::Biomolecule) sd.rep = Representation::Ribbon;
    if (s->crystal) { sd.atomScale = 0.28; sd.bondRadius = 0.12; }
    ObjectId sid = add(*d, root, s->crystal ? QStringLiteral("Supercell") : (s->name.isEmpty() ? QStringLiteral("Molecule 01") : s->name),
                       ObjectKind::Structure, sd);
    if (s->crystal) {
        UnitCellData u;
        u.structure = sid;
        for (int t = 0; t < 3; ++t) u.cell[t] = std::max(0, s->crystal->rep[t] / 2);
        add(*d, sid, QStringLiteral("Unit cell"), ObjectKind::UnitCell, u);
        d->render.background = BackgroundPreset::Graphite;
        d->render.showGrid = true;
    } else {
        d->render.background = BackgroundPreset::Silver;
        d->render.showGrid = false;
    }
    add(*d, kNoObject, QStringLiteral("Measurements"), ObjectKind::Group, GroupData{QStringLiteral("measurements")});
    Box3 b = s->bounds(2.0);
    d->homeCamera = cam(b.center(), std::max(10.0, b.radius() * 3.2), -55, 28);
    d->savedViews.push_back(view(*d, QStringLiteral("Home"), QString(), d->homeCamera));
    return d;
}

std::unique_ptr<Document> makeSiliconStudy(int rep) {
    auto d = std::make_unique<Document>();
    d->title = QStringLiteral("Silicon study");
    d->sceneKind = QStringLiteral("silicon");
    CrystalInfo ci = diamondCrystal(14, 5.431);
    ci.rep[0] = ci.rep[1] = ci.rep[2] = rep;
    auto s = buildSupercell(ci, QStringLiteral("Silicon"));
    s->sourceFormat = QStringLiteral("generated");
    ObjectId root = add(*d, kNoObject, QStringLiteral("Silicon"), ObjectKind::Group, GroupData{QStringLiteral("structure")});
    StructureData sd;
    sd.structure = s;
    sd.atomScale = 0.205;      // ~0.43 Å balls: open lattice so the section plane reads clearly
    sd.bondRadius = 0.085;
    sd.roughness = 0.30;
    sd.metallic = 0.55;        // satin silver
    sd.showBoundaryImages = true;   // close the cube faces with periodic copies (display only; counts stay 512)
    ObjectId sid = add(*d, root, QStringLiteral("Supercell"), ObjectKind::Structure, sd);
    UnitCellData u;
    u.structure = sid;
    // outline a cell that the (111) section through the supercell centre cuts through
    // (a corner-touching cell would show no section at all)
    u.cell[0] = rep / 2;
    u.cell[1] = u.cell[2] = std::max(0, rep / 2 - 1);
    add(*d, sid, QStringLiteral("Unit cell"), ObjectKind::UnitCell, u);
    PlaneData p;
    p.structure = sid;
    p.hkl = {1, 1, 1};
    Lattice SL = ci.supercell();
    p.anchor = SL.toCartesian({0.5, 0.5, 0.5});
    p.normal = ci.cell.planeNormal(p.hkl);
    p.offset = 0.0;
    ObjectId pid = add(*d, sid, QStringLiteral("Plane (111)"), ObjectKind::Plane, p);
    ObjectId guides = add(*d, root, QStringLiteral("Guides"), ObjectKind::Group, GroupData{QStringLiteral("guides")});
    {
        // world axes are available under Guides but start hidden so the lattice reads cleanly
        ObjectId ax = add(*d, guides, QStringLiteral("Axes"), ObjectKind::Axes, AxesData{0, true});
        auto o = std::make_shared<SceneObject>(*d->object(ax));
        o->visible = false;
        d->putObject(o);
    }
    add(*d, root, QStringLiteral("Measurements"), ObjectKind::Group, GroupData{QStringLiteral("measurements")});
    d->render.background = BackgroundPreset::Graphite;
    d->render.showGrid = true;
    d->render.groundShadow = true;
    Vec3 c = SL.toCartesian({0.5, 0.5, 0.5});
    double size = SL.params().a;
    d->homeCamera = cam(c + Vec3{0, 0, -0.03 * size}, size * 3.15, 112, 19);
    d->savedViews.push_back(view(*d, QStringLiteral("Isometric"), QStringLiteral("Perspective"), d->homeCamera));
    d->savedViews.push_back(view(*d, QStringLiteral("Front"), QStringLiteral("Orthographic"), cam(c, size * 2.6, -90, 0.0, true)));
    {
        SavedView v = view(*d, QStringLiteral("Section"), QStringLiteral("Clip +"), cam(c, size * 2.4, 128, 27));
        v.clipSides[pid] = int(ClipSide::Positive);
        d->savedViews.push_back(v);
    }
    d->metadata["selection"] = QString::number(pid);
    d->metadata["viewTitle"] = QStringLiteral("Silicon");
    d->metadata["viewSubtitle"] = QStringLiteral("Diamond cubic");
    return d;
}

bool findBiarylTorsion(const Structure& s, AtomId out[4]) {
    auto rings = findRings(s, 6);
    std::vector<int> ringOf(s.atoms.size(), -1);
    for (int r = 0; r < int(rings.size()); ++r)
        if (rings[r].size() == 6)
            for (int i : rings[r]) ringOf[i] = r;
    for (const Bond& b : s.bonds) {
        int ia = s.indexOf(b.a), ib = s.indexOf(b.b);
        if (ia < 0 || ib < 0 || ringOf[ia] < 0 || ringOf[ib] < 0 || ringOf[ia] == ringOf[ib]) continue;
        // orient so that the second ring contains a nitrogen next to the bonded carbon (pyridyl)
        auto hasN = [&](int center) {
            for (int n : s.neighbors(center)) if (s.atoms[n].z == 7 && ringOf[n] == ringOf[center]) return n;
            return -1;
        };
        int b2 = ia, c2 = ib;
        if (hasN(c2) < 0 && hasN(b2) >= 0) std::swap(b2, c2);
        int d2 = hasN(c2);
        if (d2 < 0) {
            for (int n : s.neighbors(c2)) if (n != b2 && ringOf[n] == ringOf[c2]) { d2 = n; break; }
        }
        int a2 = -1;
        for (int n : s.neighbors(b2)) if (n != c2 && ringOf[n] == ringOf[b2] && (a2 < 0 || s.atoms[n].id < s.atoms[a2].id)) a2 = n;
        if (a2 < 0 || d2 < 0) continue;
        out[0] = s.atoms[a2].id; out[1] = s.atoms[b2].id; out[2] = s.atoms[c2].id; out[3] = s.atoms[d2].id;
        return true;
    }
    return false;
}

std::unique_ptr<Document> makeConformerStudy(QString* error) {
    QByteArray bytes = readSampleResource(QStringLiteral("conformer.sdf"));
    ImportResult r = importStructure(QStringLiteral("conformer.sdf"), bytes);
    if (!r.ok()) { if (error) *error = r.error; return nullptr; }
    auto s = r.structure;
    alignPrincipal(*s);
    s->name = QStringLiteral("Molecule 01");
    AtomId t[4];
    if (!findBiarylTorsion(*s, t)) { if (error) *error = QStringLiteral("Conformer sample has no biaryl torsion"); return nullptr; }
    {
        // report the inter-ring twist through the acute branch: use the ortho carbon on the same side as atom 4
        const int ib = s->indexOf(t[1]), ic = s->indexOf(t[2]), id4 = s->indexOf(t[3]);
        MeasureResult cur = measureDihedral(s->atom(t[0])->pos, s->atoms[ib].pos, s->atoms[ic].pos, s->atoms[id4].pos);
        if (cur.ok && std::abs(cur.value) > 90.0) {
            for (int n : s->neighbors(ib))
                if (s->atoms[n].id != t[0] && s->atoms[n].id != t[2] && s->atoms[n].z == 6) { t[0] = s->atoms[n].id; break; }
            cur = measureDihedral(s->atom(t[0])->pos, s->atoms[ib].pos, s->atoms[ic].pos, s->atoms[id4].pos);
        }
        // the twisted biaryl has two mirror-image minima of equal energy; present the positive one
        if (cur.ok && cur.value < 0) {
            for (Atom& at : s->atoms) at.pos.x = -at.pos.x;
            s->finalize();
        }
    }
    auto d = std::make_unique<Document>();
    d->title = QStringLiteral("Conformer study");
    d->sceneKind = QStringLiteral("conformer");
    d->sources.push_back({QStringLiteral("conformer.sdf"), QStringLiteral("sdf"), bytes, QDateTime::currentDateTimeUtc()});
    ObjectId root = add(*d, kNoObject, QStringLiteral("Model"), ObjectKind::Group, GroupData{QStringLiteral("model")});
    StructureData sd;
    sd.structure = s;
    sd.atomScale = 0.24;
    sd.bondRadius = 0.105;
    sd.roughness = 0.34;
    ObjectId sid = add(*d, root, QStringLiteral("Molecule 01"), ObjectKind::Structure, sd);
    MeasurementData m;
    m.type = MeasureType::Dihedral;
    for (AtomId a : t) m.refs.push_back(AtomRef{sid, a, {0, 0, 0}});
    m.torsionEditor = true;
    m.lockLengths = true;
    m.showReference = true;
    ObjectId tid = add(*d, sid, QStringLiteral("Torsion 01"), ObjectKind::Measurement, m);
    add(*d, kNoObject, QStringLiteral("Overlays"), ObjectKind::Group, GroupData{QStringLiteral("overlays")});
    d->render.background = BackgroundPreset::Silver;
    d->render.showGrid = false;
    d->render.groundShadow = true;
    d->render.lightSoftness = 0.8;   // large studio softbox: soft contact shadows on the cyclorama
    Box3 b = s->bounds(1.0);
    d->homeCamera = cam(b.center() + Vec3{0, 0, -0.4}, b.radius() * 2.45, -132, 27);
    d->metadata["viewTitle"] = QStringLiteral("Biaryl acetamide");
    // model revisions: original and a rotated conformer
    ModelRevision orig;
    orig.id = d->nextRevisionId++;
    orig.name = QStringLiteral("Original");
    orig.created = QDateTime::currentDateTimeUtc();
    orig.objects[sid] = d->objectPtr(sid);
    d->revisions.push_back(orig);
    TorsionEdit rot = setDihedral(*s, t[0], t[1], t[2], t[3], 90.0);
    if (rot.ok) {
        auto rotObj = std::make_shared<SceneObject>(*d->object(sid));
        auto rsd = *rotObj->as<StructureData>();
        rsd.structure = rot.result;
        rotObj->data = rsd;
        ModelRevision rv;
        rv.id = d->nextRevisionId++;
        rv.name = QStringLiteral("Rotated 90\u00B0");
        rv.created = QDateTime::currentDateTimeUtc();
        rv.objects[sid] = rotObj;
        d->revisions.push_back(rv);
    }
    SavedView v0 = view(*d, QStringLiteral("Original"), QStringLiteral("Revision: Original"), d->homeCamera);
    v0.revisionRef = orig.id;
    d->savedViews.push_back(v0);
    SavedView v1 = view(*d, QStringLiteral("Rotated"), QStringLiteral("Revision: Rotated 90\u00B0"), cam(b.center(), b.radius() * 2.6, -80, 22));
    if (d->revisions.size() > 1) v1.revisionRef = d->revisions[1].id;
    d->savedViews.push_back(v1);
    d->savedViews.push_back(view(*d, QStringLiteral("Top"), QStringLiteral("Current model"), cam(b.center(), b.radius() * 2.7, -90, 89.0)));
    d->metadata["selection"] = QString::number(tid);
    return d;
}

std::unique_ptr<Document> makeOrbitalStudy(int n, int l, int m) {
    auto d = std::make_unique<Document>();
    OrbitalId oid{n, l, m};
    d->title = QStringLiteral("Orbital study");
    d->sceneKind = QStringLiteral("orbital");
    ObjectId root = add(*d, kNoObject, QStringLiteral("Hydrogen"), ObjectKind::Group, GroupData{QStringLiteral("structure")});
    ObjectId wf = add(*d, root, QStringLiteral("Wavefunction"), ObjectKind::Group, GroupData{QStringLiteral("wavefunction")});
    OrbitalData od;
    od.n = n; od.l = l; od.m = m;
    od.zEff = 1.0;
    od.isovalue = n >= 3 ? 0.0020 : (n == 2 ? 0.010 : 0.05);
    od.showRadialNodes = (n - l - 1) > 0;
    ObjectId orb = add(*d, wf, orbitalLabel(oid), ObjectKind::Orbital, od);
    QString nodeName = l == 0 ? QStringLiteral("Radial nodes") : QStringLiteral("Nodal planes");
    if (l == 2 && m == 0) nodeName = QStringLiteral("Nodal cones");
    add(*d, wf, nodeName, ObjectKind::NodalSurfaces, NodalData{orb});
    add(*d, root, QStringLiteral("Axes"), ObjectKind::Axes, AxesData{0, true});
    d->render.background = BackgroundPreset::Midnight;
    d->render.showGrid = false;
    d->render.groundShadow = false;
    double R = enclosingRadius(n, l, 1.0, 0.995) * kBohrInAngstrom;
    // look across z-oriented orbitals (m = 0) and down onto in-plane ones (xy, x²−y²)
    const bool zAxial = l > 0 && m == 0;
    d->homeCamera = cam({0, 0, 0}, R * 4.6, -84, zAxial ? 12 : 66, true);
    d->metadata["viewTitle"] = QStringLiteral("Hydrogen");
    QString sub = orbitalLabel(oid);
    d->savedViews.push_back(view(*d, QStringLiteral("Front"), sub, d->homeCamera));
    d->savedViews.push_back(view(*d, QStringLiteral("Oblique"), sub, cam({0, 0, 0}, R * 4.8, -58, 32, true)));
    d->savedViews.push_back(view(*d, QStringLiteral("Nodes"), sub, cam({0, 0, 0}, R * 4.8, -112, 18, true)));
    d->metadata["selection"] = QString::number(orb);
    return d;
}

std::unique_ptr<Document> makeMoleculeDocument(const QString& resource, const QString& title, QString* error) {
    QByteArray bytes = readSampleResource(resource);
    if (bytes.isEmpty()) { if (error) *error = QStringLiteral("Missing sample %1").arg(resource); return nullptr; }
    ImportResult r = importStructure(resource, bytes);
    if (!r.ok()) { if (error) *error = r.error; return nullptr; }
    if (!r.structure->crystal && r.structure->kind != StructureKind::Biomolecule) alignPrincipal(*r.structure);
    r.structure->name = title;
    auto d = documentForStructure(r.structure, title);
    d->sources.push_back({resource, r.format, bytes, QDateTime::currentDateTimeUtc()});
    d->sceneKind = r.structure->crystal ? QStringLiteral("crystal") : QStringLiteral("molecule");
    d->metadata["importWarnings"] = QJsonArray::fromStringList(r.warnings);
    return d;
}

std::unique_ptr<Document> makeSaltStudy(int rep) {
    CrystalInfo ci = rockSaltCrystal(11, 17, 5.6402);
    ci.rep[0] = ci.rep[1] = ci.rep[2] = rep;
    auto s = buildSupercell(ci, QStringLiteral("Sodium chloride"));
    auto d = documentForStructure(s, QStringLiteral("Sodium chloride"));
    d->sceneKind = QStringLiteral("salt");
    // space-filling ions read better for an ionic solid
    for (auto& [id, o] : d->objects)
        if (auto* sd = o->as<StructureData>()) {
            auto copy = std::make_shared<SceneObject>(*o);
            auto nsd = *sd;
            nsd.rep = Representation::SpaceFilling;
            nsd.atomScale = 0.55;
            copy->data = nsd;
            o = copy;
        }
    return d;
}

std::unique_ptr<Document> makeNucleusStudy(int z, int a) {
    auto d = std::make_unique<Document>();
    d->title = QStringLiteral("Nucleus %1").arg(elementSymbol(z));
    d->sceneKind = QStringLiteral("nucleus");
    ObjectId root = add(*d, kNoObject, QStringLiteral("%1 nucleus (schematic)").arg(elementName(z)), ObjectKind::Group, GroupData{QStringLiteral("structure")});
    add(*d, root, QStringLiteral("Nucleons"), ObjectKind::Nucleus, NucleusData{z, a, true});
    d->render.background = BackgroundPreset::Midnight;
    d->render.showGrid = false;
    d->render.groundShadow = false;
    d->homeCamera = cam({0, 0, 0}, 22.0, -55, 25);
    d->savedViews.push_back(view(*d, QStringLiteral("Home"), QStringLiteral("Schematic"), d->homeCamera));
    return d;
}

std::unique_ptr<Document> makeSample(const QString& key, QString* error) {
    if (key == QLatin1String("silicon")) return makeSiliconStudy(4);
    if (key == QLatin1String("conformer")) return makeConformerStudy(error);
    if (key == QLatin1String("orbital")) return makeOrbitalStudy(3, 2, -2);
    if (key == QLatin1String("orbital-3pz")) { auto d = makeOrbitalStudy(3, 1, 0); d->title = QStringLiteral("Hydrogen 3pz"); return d; }
    if (key == QLatin1String("ethanol")) return makeMoleculeDocument(QStringLiteral("ethanol.sdf"), QStringLiteral("Ethanol"), error);
    if (key == QLatin1String("ethanol-xyz")) return makeMoleculeDocument(QStringLiteral("ethanol.xyz"), QStringLiteral("Ethanol (XYZ)"), error);
    if (key == QLatin1String("biphenyl")) return makeMoleculeDocument(QStringLiteral("biphenyl.sdf"), QStringLiteral("Biphenyl"), error);
    if (key == QLatin1String("cyclohexane")) return makeMoleculeDocument(QStringLiteral("cyclohexane.sdf"), QStringLiteral("Cyclohexane"), error);
    if (key == QLatin1String("alanine")) return makeMoleculeDocument(QStringLiteral("alanine.sdf"), QStringLiteral("L-Alanine"), error);
    if (key == QLatin1String("crambin")) return makeMoleculeDocument(QStringLiteral("1crn.pdb"), QStringLiteral("Crambin"), error);
    if (key == QLatin1String("salt")) return makeSaltStudy(5);
    if (key == QLatin1String("silicon-cif")) return makeMoleculeDocument(QStringLiteral("silicon.cif"), QStringLiteral("Silicon (CIF)"), error);
    if (key == QLatin1String("triclinic")) return makeMoleculeDocument(QStringLiteral("triclinic_test.cif"), QStringLiteral("Triclinic test"), error);
    if (key == QLatin1String("nucleus")) return makeNucleusStudy(14, 28);
    if (error) *error = QStringLiteral("Unknown sample '%1'").arg(key);
    return nullptr;
}

} // namespace forma
