#include "ProjectFile.h"
#include "core/Elements.h"
#include "science/Volume.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <cstring>

namespace forma {
namespace {

QJsonArray vec(const Vec3& v) { return QJsonArray{v.x, v.y, v.z}; }
Vec3 vecFrom(const QJsonValue& v, Vec3 def = {}) {
    QJsonArray a = v.toArray();
    if (a.size() != 3) return def;
    return {a[0].toDouble(), a[1].toDouble(), a[2].toDouble()};
}
QString hex(uint32_t c) { return QStringLiteral("#%1").arg(c & 0xFFFFFF, 6, 16, QLatin1Char('0')).toUpper(); }
uint32_t colorFrom(const QJsonValue& v, uint32_t def) {
    QString s = v.toString();
    if (!s.startsWith(QLatin1Char('#')) || s.size() != 7) return def;
    bool ok = false;
    uint32_t c = s.mid(1).toUInt(&ok, 16);
    return ok ? c : def;
}
QJsonArray refsToJson(const std::vector<AtomRef>& refs) {
    QJsonArray a;
    for (const AtomRef& r : refs)
        a.append(QJsonObject{{"structure", QString::number(r.structure)}, {"atom", double(r.atom)},
                             {"image", QJsonArray{r.image[0], r.image[1], r.image[2]}}});
    return a;
}
std::vector<AtomRef> refsFrom(const QJsonArray& a) {
    std::vector<AtomRef> out;
    for (const QJsonValue& v : a) {
        QJsonObject o = v.toObject();
        AtomRef r;
        r.structure = o.value("structure").toString().toULongLong();
        r.atom = AtomId(o.value("atom").toDouble());
        QJsonArray im = o.value("image").toArray();
        for (int i = 0; i < 3 && i < im.size(); ++i) r.image[i] = im[i].toInt();
        out.push_back(r);
    }
    return out;
}

QJsonObject structureToJson(const Structure& s) {
    QJsonObject o;
    o["name"] = s.name;
    o["kind"] = s.kind == StructureKind::Crystal ? "crystal" : s.kind == StructureKind::Particle ? "particle"
              : s.kind == StructureKind::Biomolecule ? "biomolecule" : "molecule";
    o["sourceFormat"] = s.sourceFormat;
    o["connectivityInferred"] = s.connectivityInferred;
    o["nextAtomId"] = double(s.nextAtomId);
    o["nextBondId"] = double(s.nextBondId);
    o["warnings"] = QJsonArray::fromStringList(s.warnings);
    QJsonArray ids, zs, pos, charge, iso, label, occ, frozen, basis, image, parity, atomName, resName, chain, resSeq, hetero, nH;
    bool hasCharge = false, hasIso = false, hasLabel = false, hasOcc = false, hasFrozen = false, hasBasis = false, hasParity = false,
         hasPdb = false, hasNH = false;
    for (const Atom& a : s.atoms) {
        ids.append(double(a.id));
        zs.append(a.z);
        pos.append(a.pos.x); pos.append(a.pos.y); pos.append(a.pos.z);
        charge.append(a.charge); hasCharge |= a.charge != 0;
        iso.append(a.isotope); hasIso |= a.isotope != 0;
        label.append(a.label); hasLabel |= !a.label.isEmpty();
        occ.append(a.occupancy); hasOcc |= a.occupancy != 1.0;
        frozen.append(a.frozen); hasFrozen |= a.frozen;
        basis.append(a.basisIndex); hasBasis |= a.basisIndex >= 0;
        image.append(a.image[0]); image.append(a.image[1]); image.append(a.image[2]);
        parity.append(a.parity); hasParity |= a.parity != 0;
        atomName.append(a.atomName); resName.append(a.resName); chain.append(a.chain); resSeq.append(a.resSeq); hetero.append(a.hetero);
        hasPdb |= !a.resName.isEmpty() || !a.atomName.isEmpty();
        nH.append(a.numExplicitH); hasNH |= a.numExplicitH >= 0;
    }
    QJsonObject atoms{{"id", ids}, {"element", zs}, {"position", pos}};
    if (hasCharge) atoms["charge"] = charge;
    if (hasIso) atoms["isotope"] = iso;
    if (hasLabel) atoms["label"] = label;
    if (hasOcc) atoms["occupancy"] = occ;
    if (hasFrozen) atoms["frozen"] = frozen;
    if (hasBasis) { atoms["basisIndex"] = basis; atoms["cellImage"] = image; }
    if (hasParity) atoms["parity"] = parity;
    if (hasNH) atoms["explicitH"] = nH;
    if (hasPdb) { atoms["atomName"] = atomName; atoms["resName"] = resName; atoms["chain"] = chain; atoms["resSeq"] = resSeq; atoms["hetero"] = hetero; }
    o["atoms"] = atoms;
    QJsonArray bid, ba, bb, bo, binf, bst, bim;
    bool hasImg = false;
    for (const Bond& b : s.bonds) {
        bid.append(double(b.id)); ba.append(double(b.a)); bb.append(double(b.b)); bo.append(int(b.order));
        binf.append(b.inferred); bst.append(b.stereo);
        bim.append(b.image[0]); bim.append(b.image[1]); bim.append(b.image[2]);
        hasImg |= b.periodic();
    }
    QJsonObject bonds{{"id", bid}, {"a", ba}, {"b", bb}, {"order", bo}, {"inferred", binf}, {"stereo", bst}};
    if (hasImg) bonds["image"] = bim;
    o["bonds"] = bonds;
    if (s.crystal) {
        const CrystalInfo& c = *s.crystal;
        CellParams p = c.cell.params();
        QJsonArray basisArr;
        for (const BasisSite& b : c.basis)
            basisArr.append(QJsonObject{{"element", b.z}, {"frac", vec(b.frac)}, {"label", b.label}, {"occupancy", b.occupancy}, {"charge", b.charge}});
        o["crystal"] = QJsonObject{{"cell", QJsonObject{{"a", p.a}, {"b", p.b}, {"c", p.c}, {"alpha", p.alpha}, {"beta", p.beta}, {"gamma", p.gamma}}},
                                   {"spaceGroup", c.spaceGroup}, {"spaceGroupNumber", c.spaceGroupNumber}, {"symmetryValid", c.symmetryValid},
                                   {"symmetryNote", c.symmetryNote}, {"basis", basisArr},
                                   {"replication", QJsonArray{c.rep[0], c.rep[1], c.rep[2]}}, {"periodic", c.periodic}};
    }
    return o;
}

std::shared_ptr<Structure> structureFromJson(const QJsonObject& o, QString* error) {
    auto s = std::make_shared<Structure>();
    s->name = o.value("name").toString();
    QString k = o.value("kind").toString();
    s->kind = k == "crystal" ? StructureKind::Crystal : k == "particle" ? StructureKind::Particle : k == "biomolecule" ? StructureKind::Biomolecule : StructureKind::Molecule;
    s->sourceFormat = o.value("sourceFormat").toString();
    s->connectivityInferred = o.value("connectivityInferred").toBool();
    for (const QJsonValue& w : o.value("warnings").toArray()) s->warnings << w.toString();
    QJsonObject atoms = o.value("atoms").toObject();
    QJsonArray ids = atoms.value("id").toArray(), zs = atoms.value("element").toArray(), pos = atoms.value("position").toArray();
    const int n = ids.size();
    if (zs.size() != n || pos.size() != 3 * n) { if (error) *error = QStringLiteral("Atom arrays have inconsistent lengths"); return nullptr; }
    auto col = [&](const char* key) { return atoms.value(key).toArray(); };
    QJsonArray charge = col("charge"), iso = col("isotope"), label = col("label"), occ = col("occupancy"), frozen = col("frozen"),
               basis = col("basisIndex"), image = col("cellImage"), parity = col("parity"), atomName = col("atomName"), resName = col("resName"),
               chain = col("chain"), resSeq = col("resSeq"), hetero = col("hetero"), nH = col("explicitH");
    s->atoms.reserve(n);
    for (int i = 0; i < n; ++i) {
        Atom a;
        a.id = AtomId(ids[i].toDouble());
        a.z = zs[i].toInt();
        if (a.z < 0 || a.z > kMaxZ || a.id == 0) { if (error) *error = QStringLiteral("Invalid atom record %1").arg(i); return nullptr; }
        a.pos = {pos[3 * i].toDouble(), pos[3 * i + 1].toDouble(), pos[3 * i + 2].toDouble()};
        if (i < charge.size()) a.charge = charge[i].toInt();
        if (i < iso.size()) a.isotope = iso[i].toInt();
        if (i < label.size()) a.label = label[i].toString();
        if (i < occ.size()) a.occupancy = occ[i].toDouble(1.0);
        if (i < frozen.size()) a.frozen = frozen[i].toBool();
        if (i < basis.size()) a.basisIndex = basis[i].toInt(-1);
        if (3 * i + 2 < image.size()) for (int t = 0; t < 3; ++t) a.image[t] = image[3 * i + t].toInt();
        if (i < parity.size()) a.parity = parity[i].toInt();
        if (i < nH.size()) a.numExplicitH = nH[i].toInt(-1);
        if (i < atomName.size()) { a.atomName = atomName[i].toString(); a.resName = resName[i].toString(); a.chain = chain[i].toString(); a.resSeq = resSeq[i].toInt(); a.hetero = hetero[i].toBool(); }
        s->atoms.push_back(a);
    }
    QJsonObject bonds = o.value("bonds").toObject();
    QJsonArray bid = bonds.value("id").toArray(), ba = bonds.value("a").toArray(), bb = bonds.value("b").toArray(), bo = bonds.value("order").toArray(),
               binf = bonds.value("inferred").toArray(), bst = bonds.value("stereo").toArray(), bim = bonds.value("image").toArray();
    for (int i = 0; i < bid.size(); ++i) {
        Bond b;
        b.id = BondId(bid[i].toDouble());
        b.a = AtomId(ba.at(i).toDouble());
        b.b = AtomId(bb.at(i).toDouble());
        int ord = bo.at(i).toInt(1);
        b.order = (ord >= 0 && ord <= 4) ? BondOrder(ord) : BondOrder::Single;
        b.inferred = binf.at(i).toBool();
        b.stereo = bst.at(i).toInt();
        if (3 * i + 2 < bim.size()) for (int t = 0; t < 3; ++t) b.image[t] = bim[3 * i + t].toInt();
        s->bonds.push_back(b);
    }
    if (o.contains("crystal")) {
        QJsonObject c = o.value("crystal").toObject();
        QJsonObject cell = c.value("cell").toObject();
        CellParams p{cell.value("a").toDouble(), cell.value("b").toDouble(), cell.value("c").toDouble(),
                     cell.value("alpha").toDouble(90), cell.value("beta").toDouble(90), cell.value("gamma").toDouble(90)};
        QString why;
        if (!Lattice::validParams(p, &why)) { if (error) *error = QStringLiteral("Invalid cell: %1").arg(why); return nullptr; }
        CrystalInfo ci;
        ci.cell = Lattice(p);
        ci.spaceGroup = c.value("spaceGroup").toString();
        ci.spaceGroupNumber = c.value("spaceGroupNumber").toInt();
        ci.symmetryValid = c.value("symmetryValid").toBool();
        ci.symmetryNote = c.value("symmetryNote").toString();
        for (const QJsonValue& v : c.value("basis").toArray()) {
            QJsonObject b = v.toObject();
            ci.basis.push_back({b.value("element").toInt(), vecFrom(b.value("frac")), b.value("label").toString(), b.value("occupancy").toDouble(1), b.value("charge").toInt()});
        }
        QJsonArray rep = c.value("replication").toArray();
        for (int t = 0; t < 3; ++t) ci.rep[t] = std::clamp(rep.at(t).toInt(1), 1, 200);
        ci.periodic = c.value("periodic").toBool(true);
        s->crystal = ci;
    }
    s->finalize();
    s->nextAtomId = std::max(s->nextAtomId, AtomId(o.value("nextAtomId").toDouble(1)));
    s->nextBondId = std::max(s->nextBondId, BondId(o.value("nextBondId").toDouble(1)));
    return s;
}

QJsonObject savedViewToJson(const SavedView& v) {
    QJsonObject vis, clip;
    for (auto& [id, b] : v.visibility) vis[QString::number(id)] = b;
    for (auto& [id, c] : v.clipSides) clip[QString::number(id)] = clipSideKey(ClipSide(c));
    return QJsonObject{{"id", QString::number(v.id)}, {"name", v.name}, {"subtitle", v.subtitle}, {"camera", v.camera.toJson()},
                       {"visibility", vis}, {"clip", clip}, {"render", v.render.toJson()}, {"revision", QString::number(v.revisionRef)}};
}
SavedView savedViewFrom(const QJsonObject& o) {
    SavedView v;
    v.id = o.value("id").toString().toULongLong();
    v.name = o.value("name").toString();
    v.subtitle = o.value("subtitle").toString();
    v.camera = Camera::fromJson(o.value("camera").toObject());
    QJsonObject vis = o.value("visibility").toObject(), clip = o.value("clip").toObject();
    for (auto it = vis.begin(); it != vis.end(); ++it) v.visibility[it.key().toULongLong()] = it.value().toBool();
    for (auto it = clip.begin(); it != clip.end(); ++it) v.clipSides[it.key().toULongLong()] = int(clipSideFromKey(it.value().toString()));
    v.render = RenderSettings::fromJson(o.value("render").toObject());
    v.revisionRef = o.value("revision").toString().toULongLong();
    return v;
}

} // namespace

static QJsonObject objectToJson(const SceneObject& so, QJsonArray& blobs, QMap<QString, QByteArray>* blobData) {
    QJsonObject o{{"id", QString::number(so.id)}, {"parent", QString::number(so.parent)}, {"name", so.name},
                  {"kind", objectKindKey(so.kind)}, {"visible", so.visible}, {"expanded", so.expanded}};
    QJsonObject d;
    if (auto* g = so.as<GroupData>()) d["icon"] = g->icon;
    else if (auto* s = so.as<StructureData>()) {
        if (s->structure) d["structure"] = structureToJson(*s->structure);
        d["representation"] = representationKey(s->rep);
        d["colors"] = colorSchemeKey(s->colors);
        d["atomScale"] = s->atomScale;
        d["bondRadius"] = s->bondRadius;
        d["showAtoms"] = s->showAtoms;
        d["showBonds"] = s->showBonds;
        d["showBoundaryImages"] = s->showBoundaryImages;
        d["uniformColor"] = hex(s->uniformColor);
        d["roughness"] = s->roughness;
        d["metallic"] = s->metallic;
    } else if (auto* u = so.as<UnitCellData>()) {
        d = QJsonObject{{"structure", QString::number(u->structure)}, {"cell", QJsonArray{u->cell[0], u->cell[1], u->cell[2]}},
                        {"color", hex(u->color)}, {"lineWidth", u->lineWidth}};
    } else if (auto* p = so.as<PlaneData>()) {
        d = QJsonObject{{"structure", QString::number(p->structure)}, {"useMiller", p->useMiller},
                        {"hkl", QJsonArray{p->hkl.h, p->hkl.k, p->hkl.l}}, {"normal", vec(p->normal)}, {"anchor", vec(p->anchor)},
                        {"offset", p->offset}, {"clip", clipSideKey(p->clip)}, {"showPlane", p->showPlane}, {"color", hex(p->color)},
                        {"opacity", p->opacity}, {"extent", planeExtentKey(p->extent)}, {"highlightSites", p->highlightSites},
                        {"highlightTolerance", p->highlightTolerance}};
    } else if (auto* m = so.as<MeasurementData>()) {
        d = QJsonObject{{"type", measureTypeKey(m->type)}, {"refs", refsToJson(m->refs)}, {"minimumImage", m->minimumImage},
                        {"pinned", m->pinned}, {"torsionEditor", m->torsionEditor}, {"constraint", m->constraint}, {"target", m->target},
                        {"tolerance", m->tolerance}, {"lockLengths", m->lockLengths}, {"showReference", m->showReference}, {"note", m->note}};
    } else if (auto* a = so.as<AnnotationData>()) {
        d = QJsonObject{{"text", a->text}, {"anchoredToAtom", a->anchoredToAtom}, {"atom", refsToJson({a->atom})}, {"point", vec(a->point)}, {"color", hex(a->color)}};
    } else if (auto* orb = so.as<OrbitalData>()) {
        d = QJsonObject{{"n", orb->n}, {"l", orb->l}, {"m", orb->m}, {"zEff", orb->zEff}, {"representation", orbitalRepKey(orb->rep)},
                        {"isovalue", orb->isovalue}, {"opacity", orb->opacity}, {"phasePositive", hex(orb->phasePositive)},
                        {"phaseNegative", hex(orb->phaseNegative)}, {"showNodes", orb->showNodes}, {"showNodalPlanes", orb->showNodalPlanes},
                        {"showRadialNodes", orb->showRadialNodes}, {"showNodalLines", orb->showNodalLines}, {"gridResolution", orb->gridResolution}, {"extent", orb->extent},
                        {"pointSamples", orb->pointSamples}, {"seed", QString::number(orb->seed)}, {"sliceNormal", vec(orb->sliceNormal)},
                        {"sliceOffset", orb->sliceOffset}, {"isolatedReference", orb->isolatedReference}, {"referenceNote", orb->referenceNote},
                        {"units", "bohr"}};
    } else if (auto* nd = so.as<NodalData>()) {
        d["orbital"] = QString::number(nd->orbital);
    } else if (auto* ax = so.as<AxesData>()) {
        d = QJsonObject{{"length", ax->length}, {"labels", ax->labels}};
    } else if (auto* v = so.as<VolumeData>()) {
        QString path = QStringLiteral("volumes/%1.f32").arg(so.id);
        d = QJsonObject{{"isovalue", v->isovalue}, {"opacity", v->opacity}, {"positive", hex(v->positive)}, {"negative", hex(v->negative)},
                        {"signed", v->signedData}, {"representation", orbitalRepKey(v->rep)}, {"sourceName", v->sourceName}};
        if (v->grid) {
            const VolumeGrid& g = *v->grid;
            QJsonArray atoms;
            for (const VolumeAtom& at : g.atoms) atoms.append(QJsonObject{{"z", at.z}, {"charge", at.charge}, {"pos", vec(at.pos)}});
            d["grid"] = QJsonObject{{"title", g.title}, {"comment", g.comment}, {"origin", vec(g.origin)},
                                    {"axes", QJsonArray{vec(g.axis[0]), vec(g.axis[1]), vec(g.axis[2])}},
                                    {"dims", QJsonArray{g.n[0], g.n[1], g.n[2]}}, {"sourceUnit", unitKey(g.sourceUnit)},
                                    {"valueUnit", g.valueUnit}, {"atoms", atoms}, {"data", path}, {"encoding", "float32-le"}};
            if (blobData) {
                QByteArray raw(reinterpret_cast<const char*>(g.values.data()), qsizetype(g.values.size() * sizeof(float)));
                blobData->insert(path, raw);
            }
            blobs.append(path);
        }
    } else if (auto* nu = so.as<NucleusData>()) {
        d = QJsonObject{{"z", nu->z}, {"a", nu->a}, {"showComposition", nu->showComposition}};
    }
    o["data"] = d;
    return o;
}

static SceneObjectPtr objectFromJson(const QJsonObject& o, const std::function<QByteArray(const QString&)>& blob, QStringList& warnings, QString* error) {
    auto so = std::make_shared<SceneObject>();
    so->id = o.value("id").toString().toULongLong();
    so->parent = o.value("parent").toString().toULongLong();
    so->name = o.value("name").toString();
    so->kind = objectKindFromKey(o.value("kind").toString());
    so->visible = o.value("visible").toBool(true);
    so->expanded = o.value("expanded").toBool(true);
    if (so->id == 0) { if (error) *error = QStringLiteral("Object without id"); return nullptr; }
    QJsonObject d = o.value("data").toObject();
    switch (so->kind) {
    case ObjectKind::Group: so->data = GroupData{d.value("icon").toString(QStringLiteral("group"))}; break;
    case ObjectKind::Structure: {
        StructureData s;
        QString err;
        s.structure = structureFromJson(d.value("structure").toObject(), &err);
        if (!s.structure) { if (error) *error = QStringLiteral("Structure '%1': %2").arg(so->name, err); return nullptr; }
        s.rep = representationFromKey(d.value("representation").toString());
        s.colors = colorSchemeFromKey(d.value("colors").toString());
        s.atomScale = clampd(d.value("atomScale").toDouble(0.3), 0.05, 1.5);
        s.bondRadius = clampd(d.value("bondRadius").toDouble(0.11), 0.01, 1.0);
        s.showAtoms = d.value("showAtoms").toBool(true);
        s.showBonds = d.value("showBonds").toBool(true);
        s.showBoundaryImages = d.value("showBoundaryImages").toBool(true);
        s.uniformColor = colorFrom(d.value("uniformColor"), s.uniformColor);
        s.roughness = clampd(d.value("roughness").toDouble(0.38), 0.02, 1.0);
        s.metallic = clampd(d.value("metallic").toDouble(0.0), 0, 1);
        so->data = s;
        break;
    }
    case ObjectKind::UnitCell: {
        UnitCellData u;
        u.structure = d.value("structure").toString().toULongLong();
        QJsonArray c = d.value("cell").toArray();
        for (int t = 0; t < 3; ++t) u.cell[t] = c.at(t).toInt(0);
        u.color = colorFrom(d.value("color"), u.color);
        u.lineWidth = clampd(d.value("lineWidth").toDouble(1.6), 0.5, 8);
        so->data = u;
        break;
    }
    case ObjectKind::Plane: {
        PlaneData p;
        p.structure = d.value("structure").toString().toULongLong();
        p.useMiller = d.value("useMiller").toBool(true);
        QJsonArray h = d.value("hkl").toArray();
        p.hkl = {h.at(0).toInt(1), h.at(1).toInt(1), h.at(2).toInt(1)};
        p.normal = normalize(vecFrom(d.value("normal"), p.normal));
        p.anchor = vecFrom(d.value("anchor"));
        p.offset = d.value("offset").toDouble();
        p.clip = clipSideFromKey(d.value("clip").toString());
        p.showPlane = d.value("showPlane").toBool(true);
        p.color = colorFrom(d.value("color"), p.color);
        p.opacity = clampd(d.value("opacity").toDouble(0.35), 0, 1);
        p.extent = planeExtentFromKey(d.value("extent").toString());
        p.highlightSites = d.value("highlightSites").toBool(true);
        p.highlightTolerance = clampd(d.value("highlightTolerance").toDouble(0.4), 0.01, 5);
        if (p.useMiller && p.hkl.isZero()) { p.hkl = {1, 1, 1}; warnings << QStringLiteral("Plane '%1' had Miller indices (000); reset to (111)").arg(so->name); }
        so->data = p;
        break;
    }
    case ObjectKind::Measurement: {
        MeasurementData m;
        m.type = measureTypeFromKey(d.value("type").toString());
        m.refs = refsFrom(d.value("refs").toArray());
        m.minimumImage = d.value("minimumImage").toBool();
        m.pinned = d.value("pinned").toBool(true);
        m.torsionEditor = d.value("torsionEditor").toBool();
        m.constraint = d.value("constraint").toBool();
        m.target = d.value("target").toDouble();
        m.tolerance = d.value("tolerance").toDouble(0.01);
        m.lockLengths = d.value("lockLengths").toBool(true);
        m.showReference = d.value("showReference").toBool(true);
        m.note = d.value("note").toString();
        so->data = m;
        break;
    }
    case ObjectKind::Annotation: {
        AnnotationData a;
        a.text = d.value("text").toString();
        a.anchoredToAtom = d.value("anchoredToAtom").toBool();
        auto r = refsFrom(d.value("atom").toArray());
        if (!r.empty()) a.atom = r[0];
        a.point = vecFrom(d.value("point"));
        a.color = colorFrom(d.value("color"), a.color);
        so->data = a;
        break;
    }
    case ObjectKind::Orbital: {
        OrbitalData orb;
        orb.n = std::clamp(d.value("n").toInt(1), 1, 7);
        orb.l = std::clamp(d.value("l").toInt(0), 0, orb.n - 1);
        orb.m = std::clamp(d.value("m").toInt(0), -orb.l, orb.l);
        orb.zEff = clampd(d.value("zEff").toDouble(1.0), 0.1, 120);
        orb.rep = orbitalRepFromKey(d.value("representation").toString());
        orb.isovalue = clampd(d.value("isovalue").toDouble(0.002), 1e-8, 10);
        orb.opacity = clampd(d.value("opacity").toDouble(0.72), 0, 1);
        orb.phasePositive = colorFrom(d.value("phasePositive"), orb.phasePositive);
        orb.phaseNegative = colorFrom(d.value("phaseNegative"), orb.phaseNegative);
        orb.showNodes = d.value("showNodes").toBool(true);
        orb.showNodalPlanes = d.value("showNodalPlanes").toBool(true);
        orb.showRadialNodes = d.value("showRadialNodes").toBool(false);
        orb.showNodalLines = d.value("showNodalLines").toBool(false);
        orb.gridResolution = std::clamp(d.value("gridResolution").toInt(160), 32, 384);
        orb.extent = clampd(d.value("extent").toDouble(0), 0, 500);
        orb.pointSamples = std::clamp(d.value("pointSamples").toInt(200000), 0, 5000000);
        orb.seed = d.value("seed").toString().toULongLong();
        orb.sliceNormal = normalize(vecFrom(d.value("sliceNormal"), {0, 0, 1}));
        orb.sliceOffset = d.value("sliceOffset").toDouble();
        orb.isolatedReference = d.value("isolatedReference").toBool();
        orb.referenceNote = d.value("referenceNote").toString();
        so->data = orb;
        break;
    }
    case ObjectKind::NodalSurfaces: so->data = NodalData{d.value("orbital").toString().toULongLong()}; break;
    case ObjectKind::Axes: so->data = AxesData{d.value("length").toDouble(0), d.value("labels").toBool(true)}; break;
    case ObjectKind::Volume: {
        VolumeData v;
        v.isovalue = d.value("isovalue").toDouble(0.02);
        v.opacity = clampd(d.value("opacity").toDouble(0.7), 0, 1);
        v.positive = colorFrom(d.value("positive"), v.positive);
        v.negative = colorFrom(d.value("negative"), v.negative);
        v.signedData = d.value("signed").toBool(true);
        v.rep = orbitalRepFromKey(d.value("representation").toString());
        v.sourceName = d.value("sourceName").toString();
        QJsonObject gj = d.value("grid").toObject();
        if (!gj.isEmpty()) {
            auto g = std::make_shared<VolumeGrid>();
            g->title = gj.value("title").toString();
            g->comment = gj.value("comment").toString();
            g->origin = vecFrom(gj.value("origin"));
            QJsonArray ax = gj.value("axes").toArray();
            for (int t = 0; t < 3; ++t) g->axis[t] = vecFrom(ax.at(t));
            QJsonArray dims = gj.value("dims").toArray();
            size_t total = 1;
            for (int t = 0; t < 3; ++t) { g->n[t] = std::clamp(dims.at(t).toInt(0), 0, 4096); total *= size_t(g->n[t]); }
            g->sourceUnit = unitFromKey(gj.value("sourceUnit").toString());
            g->valueUnit = gj.value("valueUnit").toString();
            for (const QJsonValue& av : gj.value("atoms").toArray()) {
                QJsonObject ao = av.toObject();
                g->atoms.push_back({ao.value("z").toInt(), ao.value("charge").toDouble(), vecFrom(ao.value("pos"))});
            }
            QByteArray raw = blob(gj.value("data").toString());
            if (size_t(raw.size()) != total * sizeof(float)) {
                warnings << QStringLiteral("Volume '%1' data is missing or truncated; volume dropped").arg(so->name);
            } else {
                g->values.resize(total);
                std::memcpy(g->values.data(), raw.constData(), size_t(raw.size()));
                g->updateRange();
                v.grid = g;
            }
        }
        so->data = v;
        break;
    }
    case ObjectKind::Nucleus: {
        NucleusData nu;
        nu.z = std::clamp(d.value("z").toInt(1), 1, kMaxZ);
        nu.a = std::clamp(d.value("a").toInt(1), nu.z, 300);
        nu.showComposition = d.value("showComposition").toBool(true);
        so->data = nu;
        break;
    }
    }
    return so;
}

QJsonObject documentToJson(const Document& doc) {
    QJsonObject root;
    root["format"] = kProjectFormatId;
    root["schemaVersion"] = kProjectSchemaVersion;
    root["application"] = QStringLiteral("FORMA " FORMA_VERSION);
    root["units"] = QJsonObject{{"length", "angstrom"}, {"angle", "degree"}, {"orbitalLength", "bohr"}};
    root["document"] = QJsonObject{{"title", doc.title}, {"uuid", doc.uuid}, {"sceneKind", doc.sceneKind},
                                   {"nextObjectId", QString::number(doc.nextObjectId)}, {"nextViewId", QString::number(doc.nextViewId)},
                                   {"nextRevisionId", QString::number(doc.nextRevisionId)}, {"homeCamera", doc.homeCamera.toJson()},
                                   {"metadata", doc.metadata}};
    QJsonArray objects, order, blobs;
    for (ObjectId id : doc.order) {
        if (const SceneObject* o = doc.object(id)) objects.append(objectToJson(*o, blobs, nullptr));
        order.append(QString::number(id));
    }
    root["objects"] = objects;
    root["order"] = order;
    QJsonArray views;
    for (const SavedView& v : doc.savedViews) views.append(savedViewToJson(v));
    root["savedViews"] = views;
    QJsonArray revs;
    for (const ModelRevision& r : doc.revisions) {
        QJsonArray objs;
        QJsonArray dummy;
        for (auto& [id, ptr] : r.objects) if (ptr) objs.append(objectToJson(*ptr, dummy, nullptr));
        revs.append(QJsonObject{{"id", QString::number(r.id)}, {"name", r.name}, {"created", r.created.toString(Qt::ISODate)}, {"objects", objs}});
    }
    root["revisions"] = revs;
    root["render"] = doc.render.toJson();
    QJsonArray sources;
    for (int i = 0; i < int(doc.sources.size()); ++i) {
        const SourceFile& s = doc.sources[i];
        sources.append(QJsonObject{{"name", s.name}, {"format", s.format}, {"path", QStringLiteral("sources/%1-%2").arg(i).arg(QFileInfo(s.name).fileName())},
                                   {"sha256", QString::fromLatin1(QCryptographicHash::hash(s.bytes, QCryptographicHash::Sha256).toHex())},
                                   {"imported", s.imported.toString(Qt::ISODate)}, {"bytes", double(s.bytes.size())}});
    }
    root["sources"] = sources;
    return root;
}

int migrateProjectJson(QJsonObject& root, QStringList* notes) {
    int v = root.value("schemaVersion").toInt(0);
    int original = v;
    if (root.value("format").toString() != QLatin1String(kProjectFormatId) && v != 0) return -1;
    if (v > kProjectSchemaVersion) return -1;
    if (v == 0) {
        // v0 (pre-release prototype): planes stored "miller" instead of "hkl", no "units", objects keyed "items".
        if (root.contains("items") && !root.contains("objects")) root["objects"] = root.take("items");
        QJsonArray objs = root.value("objects").toArray();
        for (int i = 0; i < objs.size(); ++i) {
            QJsonObject o = objs[i].toObject();
            QJsonObject d = o.value("data").toObject();
            if (d.contains("miller") && !d.contains("hkl")) d["hkl"] = d.take("miller");
            o["data"] = d;
            objs[i] = o;
        }
        root["objects"] = objs;
        root["format"] = kProjectFormatId;
        root["units"] = QJsonObject{{"length", "angstrom"}, {"angle", "degree"}, {"orbitalLength", "bohr"}};
        root["schemaVersion"] = 1;
        if (notes) *notes << QStringLiteral("Project migrated from schema 0 to 1");
        v = 1;
    }
    return original;
}

ProjectLoadResult documentFromJson(QJsonObject root, const std::function<QByteArray(const QString&)>& blob) {
    ProjectLoadResult r;
    int from = migrateProjectJson(root, &r.warnings);
    if (from < 0) {
        int v = root.value("schemaVersion").toInt();
        r.error = v > kProjectSchemaVersion
                      ? QStringLiteral("This project was written by a newer FORMA (schema %1); this version reads schema %2 and older").arg(v).arg(kProjectSchemaVersion)
                      : QStringLiteral("Not a FORMA project (format identifier missing)");
        return r;
    }
    if (from < kProjectSchemaVersion) r.migratedFrom = from;
    QJsonObject units = root.value("units").toObject();
    if (units.value("length").toString(QStringLiteral("angstrom")) != QLatin1String("angstrom")) {
        r.error = QStringLiteral("Unsupported length unit in project");
        return r;
    }
    auto doc = std::make_unique<Document>();
    QJsonObject d = root.value("document").toObject();
    doc->title = d.value("title").toString(QStringLiteral("Untitled"));
    doc->uuid = d.value("uuid").toString(doc->uuid);
    doc->sceneKind = d.value("sceneKind").toString();
    doc->homeCamera = Camera::fromJson(d.value("homeCamera").toObject());
    doc->metadata = d.value("metadata").toObject();
    QJsonArray objs = root.value("objects").toArray();
    if (objs.size() > 100000) { r.error = QStringLiteral("Too many scene objects"); return r; }
    for (const QJsonValue& v : objs) {
        QString err;
        SceneObjectPtr so = objectFromJson(v.toObject(), blob, r.warnings, &err);
        if (!so) { r.error = err.isEmpty() ? QStringLiteral("Malformed scene object") : err; return r; }
        doc->objects[so->id] = so;
    }
    for (const QJsonValue& v : root.value("order").toArray()) {
        ObjectId id = v.toString().toULongLong();
        if (doc->objects.count(id) && std::find(doc->order.begin(), doc->order.end(), id) == doc->order.end()) doc->order.push_back(id);
    }
    for (auto& [id, _] : doc->objects)
        if (std::find(doc->order.begin(), doc->order.end(), id) == doc->order.end()) doc->order.push_back(id);
    // drop dangling parents
    for (auto& [id, so] : doc->objects)
        if (so->parent != kNoObject && !doc->objects.count(so->parent)) {
            auto copy = std::make_shared<SceneObject>(*so);
            copy->parent = kNoObject;
            so = copy;
            r.warnings << QStringLiteral("Object '%1' had a missing parent and was moved to the top level").arg(copy->name);
        }
    for (const QJsonValue& v : root.value("savedViews").toArray()) doc->savedViews.push_back(savedViewFrom(v.toObject()));
    for (const QJsonValue& v : root.value("revisions").toArray()) {
        QJsonObject ro = v.toObject();
        ModelRevision rev;
        rev.id = ro.value("id").toString().toULongLong();
        rev.name = ro.value("name").toString();
        rev.created = QDateTime::fromString(ro.value("created").toString(), Qt::ISODate);
        for (const QJsonValue& ov : ro.value("objects").toArray()) {
            QString err;
            if (SceneObjectPtr so = objectFromJson(ov.toObject(), blob, r.warnings, &err)) rev.objects[so->id] = so;
        }
        doc->revisions.push_back(rev);
    }
    doc->render = RenderSettings::fromJson(root.value("render").toObject());
    for (const QJsonValue& v : root.value("sources").toArray()) {
        QJsonObject so = v.toObject();
        SourceFile sf;
        sf.name = so.value("name").toString();
        sf.format = so.value("format").toString();
        sf.imported = QDateTime::fromString(so.value("imported").toString(), Qt::ISODate);
        sf.bytes = blob(so.value("path").toString());
        QString sha = QString::fromLatin1(QCryptographicHash::hash(sf.bytes, QCryptographicHash::Sha256).toHex());
        if (sha != so.value("sha256").toString()) r.warnings << QStringLiteral("Preserved source '%1' failed its checksum").arg(sf.name);
        doc->sources.push_back(sf);
    }
    doc->nextObjectId = 1;
    for (auto& [id, _] : doc->objects) doc->nextObjectId = std::max(doc->nextObjectId, id + 1);
    doc->nextObjectId = std::max(doc->nextObjectId, ObjectId(d.value("nextObjectId").toString().toULongLong()));
    doc->nextViewId = std::max<uint64_t>(1, d.value("nextViewId").toString().toULongLong());
    for (const SavedView& v : doc->savedViews) doc->nextViewId = std::max(doc->nextViewId, v.id + 1);
    doc->nextRevisionId = std::max<uint64_t>(1, d.value("nextRevisionId").toString().toULongLong());
    for (const ModelRevision& rv : doc->revisions) doc->nextRevisionId = std::max(doc->nextRevisionId, rv.id + 1);
    r.doc = std::move(doc);
    return r;
}

bool isSafeArchivePath(const QString& p) {
    if (p.isEmpty() || p.size() > 512) return false;
    if (p.startsWith(QLatin1Char('/')) || p.startsWith(QLatin1Char('\\'))) return false;
    if (p.contains(QLatin1Char('\\')) || p.contains(QLatin1Char(':'))) return false;
    for (const QString& part : p.split(QLatin1Char('/')))
        if (part == QLatin1String("..") || part == QLatin1String(".")) return false;
    return true;
}

QByteArray saveProjectBytes(const Document& doc, QString* error) {
    QJsonObject root = documentToJson(doc);
    QMap<QString, QByteArray> blobData;
    QJsonArray blobs;
    // re-serialise objects to collect binary payloads
    for (ObjectId id : doc.order)
        if (const SceneObject* o = doc.object(id)) objectToJson(*o, blobs, &blobData);
    QByteArray zip;
    QBuffer buf(&zip);
    if (!buf.open(QIODevice::WriteOnly)) { if (error) *error = QStringLiteral("Cannot open buffer"); return {}; }
    QZipWriter w(&buf);
    w.setCompressionPolicy(QZipWriter::AutoCompress);
    w.addFile(QStringLiteral("mimetype"), QByteArray("application/x-forma-project"));
    w.addFile(QStringLiteral("forma.json"), QJsonDocument(root).toJson(QJsonDocument::Indented));
    for (auto it = blobData.begin(); it != blobData.end(); ++it) w.addFile(it.key(), it.value());
    for (int i = 0; i < int(doc.sources.size()); ++i)
        w.addFile(QStringLiteral("sources/%1-%2").arg(i).arg(QFileInfo(doc.sources[i].name).fileName()), doc.sources[i].bytes);
    w.close();
    if (w.status() != QZipWriter::NoError) { if (error) *error = QStringLiteral("Failed to write project archive"); return {}; }
    return zip;
}

bool saveProjectFile(const Document& doc, const QString& path, QString* error) {
    QByteArray bytes = saveProjectBytes(doc, error);
    if (bytes.isEmpty()) return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
    if (f.write(bytes) != bytes.size()) { if (error) *error = f.errorString(); f.cancelWriting(); return false; }
    if (!f.commit()) { if (error) *error = QStringLiteral("Could not replace %1: %2").arg(path, f.errorString()); return false; }
    return true;
}

namespace {
/// Raw entry names from the ZIP central directory.  QZipReader normalises names
/// (it silently strips leading "../" and "/"), so unsafe names are detected here.
bool rawZipEntryNames(const QByteArray& zip, QStringList& names, QString& error) {
    auto u16 = [&](qsizetype o) { return quint32(quint8(zip[o])) | (quint32(quint8(zip[o + 1])) << 8); };
    auto u32 = [&](qsizetype o) { return u16(o) | (u16(o + 2) << 16); };
    const qsizetype n = zip.size();
    qsizetype eocd = -1;
    for (qsizetype i = n - 22; i >= 0 && i >= n - 22 - 65535; --i)
        if (u32(i) == 0x06054b50u) { eocd = i; break; }
    if (eocd < 0) { error = QStringLiteral("Project archive is damaged (no ZIP directory)"); return false; }
    quint32 count = u16(eocd + 10), cdSize = u32(eocd + 12), cdOff = u32(eocd + 16);
    if (count == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOff == 0xFFFFFFFFu) { error = QStringLiteral("ZIP64 project archives are not supported"); return false; }
    if (qint64(cdOff) + cdSize > eocd) { error = QStringLiteral("Project archive directory is out of bounds"); return false; }
    qsizetype p = cdOff;
    for (quint32 e = 0; e < count; ++e) {
        if (p + 46 > eocd || u32(p) != 0x02014b50u) { error = QStringLiteral("Project archive directory is corrupt"); return false; }
        quint32 nameLen = u16(p + 28), extraLen = u16(p + 30), commentLen = u16(p + 32);
        if (p + 46 + nameLen > eocd) { error = QStringLiteral("Project archive directory is corrupt"); return false; }
        names << QString::fromUtf8(zip.constData() + p + 46, nameLen);
        p += 46 + nameLen + extraLen + commentLen;
    }
    return true;
}
} // namespace

ProjectLoadResult loadProjectBytes(const QByteArray& zip, const ProjectLimits& lim) {
    ProjectLoadResult r;
    if (!zip.startsWith("PK")) { r.error = QStringLiteral("Not a FORMA project (missing ZIP signature)"); return r; }
    {
        QStringList raw;
        if (!rawZipEntryNames(zip, raw, r.error)) return r;
        if (raw.size() > lim.maxEntries) { r.error = QStringLiteral("Project archive has too many entries (%1)").arg(raw.size()); return r; }
        for (const QString& name : raw) {
            QString f = name.endsWith(u'/') ? name.chopped(1) : name;
            if (!isSafeArchivePath(f)) { r.error = QStringLiteral("Unsafe path in project archive: %1").arg(name); return r; }
        }
    }
    QBuffer buf(const_cast<QByteArray*>(&zip));
    buf.open(QIODevice::ReadOnly);
    QZipReader z(&buf);
    if (!z.isReadable() || z.status() != QZipReader::NoError) { r.error = QStringLiteral("Project archive is damaged or unreadable"); return r; }
    const auto entries = z.fileInfoList();
    if (entries.size() > lim.maxEntries) { r.error = QStringLiteral("Project archive has too many entries (%1)").arg(entries.size()); return r; }
    qint64 total = 0;
    QHash<QString, qint64> sizes;
    for (const QZipReader::FileInfo& fi : entries) {
        if (fi.isSymLink) { r.error = QStringLiteral("Project archive contains a symbolic link: rejected"); return r; }
        if (fi.isDir) continue;
        if (!isSafeArchivePath(fi.filePath)) { r.error = QStringLiteral("Unsafe path in project archive: %1").arg(fi.filePath); return r; }
        if (fi.size > lim.maxEntryBytes) { r.error = QStringLiteral("Entry %1 is too large").arg(fi.filePath); return r; }
        total += fi.size;
        sizes.insert(fi.filePath, fi.size);
    }
    if (total > lim.maxTotalBytes) { r.error = QStringLiteral("Project expands to more than the allowed size"); return r; }
    if (zip.size() > 0 && double(total) / double(zip.size()) > lim.maxCompressionRatio) {
        r.error = QStringLiteral("Project archive compression ratio is implausible (possible zip bomb)");
        return r;
    }
    if (!sizes.contains(QStringLiteral("forma.json"))) { r.error = QStringLiteral("Project archive has no forma.json manifest"); return r; }
    QByteArray manifest = z.fileData(QStringLiteral("forma.json"));
    QJsonParseError pe;
    QJsonDocument jd = QJsonDocument::fromJson(manifest, &pe);
    if (pe.error != QJsonParseError::NoError || !jd.isObject()) {
        r.error = QStringLiteral("Project manifest is not valid JSON: %1 at offset %2").arg(pe.errorString()).arg(pe.offset);
        return r;
    }
    auto blob = [&](const QString& path) -> QByteArray {
        if (!isSafeArchivePath(path) || !sizes.contains(path)) return {};
        QByteArray d = z.fileData(path);
        if (d.size() != sizes.value(path)) return {};
        return d;
    };
    r = documentFromJson(jd.object(), blob);
    return r;
}

ProjectLoadResult loadProjectFile(const QString& path, const ProjectLimits& lim) {
    ProjectLoadResult r;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { r.error = QStringLiteral("Cannot open %1: %2").arg(path, f.errorString()); return r; }
    if (f.size() > lim.maxTotalBytes) { r.error = QStringLiteral("Project file is too large"); return r; }
    r = loadProjectBytes(f.readAll(), lim);
    if (r.doc) r.doc->filePath = path;
    return r;
}

} // namespace forma
