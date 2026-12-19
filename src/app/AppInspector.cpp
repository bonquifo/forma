// Inspector: reads fields for the focused object, previews edits as overrides
// (never touching history) and commits them as one command on Apply.
#include "AppController.h"
#include "core/Elements.h"
#include "science/Chemistry.h"
#include "science/Constraints.h"
#include "science/Crystal.h"
#include "science/Geometry.h"
#include "science/Nucleus.h"
#include "science/Orbital.h"
#include <QColor>
#include <QGuiApplication>
#include <QLocale>
#include <map>
#include <tuple>

namespace forma {

static QString hexColor(uint32_t rgb) { return QStringLiteral("#%1").arg(rgb & 0xFFFFFF, 6, 16, QLatin1Char('0')).toUpper(); }
static bool parseHex(const QVariant& v, uint32_t& out) {
    QColor c(v.toString().trimmed());
    if (!c.isValid()) return false;
    out = (uint32_t(c.red()) << 16) | (uint32_t(c.green()) << 8) | uint32_t(c.blue());
    return true;
}

struct NamedColor { uint32_t rgb; const char* name; };
static const NamedColor kPlaneColors[] = {
    {0xE3A13B, "Amber"}, {0x9BADFF, "Periwinkle"}, {0x4FC3B8, "Teal"}, {0xE57A8A, "Rose"}, {0x8BC77A, "Sage"}, {0xB3BAC6, "Slate"}, {0xF0F2F5, "White"},
};
static QString colorName(uint32_t rgb) {
    for (auto& c : kPlaneColors)
        if (c.rgb == rgb) return QString::fromLatin1(c.name);
    return hexColor(rgb);
}
static QVariantList colorChoices() {
    QVariantList l;
    for (auto& c : kPlaneColors) l.append(QVariantMap{{"value", hexColor(c.rgb)}, {"text", QString::fromLatin1(c.name)}});
    return l;
}
static QVariantMap choice(const QString& value, const QString& text) { return QVariantMap{{"value", value}, {"text", text}}; }

// ============================================================================ plumbing
SceneObjectPtr AppController::current(ObjectId id) const {
    auto it = m_overrides.find(id);
    if (it != m_overrides.end()) return it->second;
    return m_doc->objectPtr(id);
}

void AppController::setOverride(SceneObjectPtr o) { m_overrides[o->id] = std::move(o); }

bool AppController::mutateObject(ObjectId id, const std::function<bool(SceneObject&)>& f) {
    SceneObjectPtr cur = current(id);
    if (!cur) return false;
    auto c = std::make_shared<SceneObject>(*cur);
    if (!f(*c)) return false;
    setOverride(c);
    return true;
}

RenderSettings& AppController::pendingRender() {
    if (!m_pendingRender) m_pendingRender = m_doc->render;
    return *m_pendingRender;
}

bool AppController::pendingKind() const {
    return m_inspectorKind == QLatin1String("torsion") || m_inspectorKind == QLatin1String("atoms") || m_structurePending.cell ||
           m_structurePending.rep;
}

void AppController::clearPending() {
    m_overrides.clear();
    m_pendingRender.reset();
    m_torsionRef.reset();
    m_previewStructure = kNoObject;
    m_previewReference.reset();
    m_torsionPending = {};
    m_structurePending = {};
    m_atomPending = {};
    m_pendingText.clear();
    m_inspectorError.clear();
    m_pendingBlocked = false;
}

void AppController::revert() {
    const bool hadRender = m_pendingRender.has_value();
    clearPending();
    scheduleSnapshot();
    refreshInspector();
    refreshStatus();
    emit panesChanged();
    if (hadRender) emit pathTraceChanged();
}

void AppController::apply() {
    if (!inspectorDirty()) return;
    if (m_pendingBlocked) {
        emit notify(m_inspectorError.isEmpty() ? tr("This edit cannot be applied.") : m_inspectorError, QStringLiteral("error"));
        return;
    }
    const QString text = m_pendingText.isEmpty() ? tr("Edit %1").arg(m_inspectorTitle) : m_pendingText;
    DocumentEdit e(*m_doc, text);
    for (auto& [id, o] : m_overrides)
        if (m_doc->object(id)) e.replace(o);
    if (m_pendingRender && !(*m_pendingRender == m_doc->render)) e.setRender(*m_pendingRender);
    auto cmd = e.finish();
    const bool hadRender = m_pendingRender.has_value();
    clearPending();
    pushCommand(std::move(cmd));
    if (hadRender) emit pathTraceChanged();
    setStatus(QStringLiteral("Ready"), text);
}

void AppController::commitField() {
    if (!pendingKind()) apply();
}

void AppController::setField(const QString& key, const QVariant& value, bool commit) {
    m_inspectorError.clear();
    m_pendingBlocked = false;
    const bool changed = writeField(key, value);
    scheduleSnapshot();
    refreshInspector();
    emit panesChanged();
    if (key.startsWith(QLatin1String("render."))) emit pathTraceChanged();
    if (changed && commit && !pendingKind()) apply();
}

// ============================================================================ refresh
void AppController::refreshInspector() {
    QString kind, title;
    QVariantMap m;
    ObjectId target = kNoObject;
    if (m_sel.atomCount() || m_sel.bondCount()) {
        kind = QStringLiteral("atoms");
        m = readAtoms();
        title = m.value(QStringLiteral("title")).toString();
    } else if (m_sel.primary && m_doc->object(m_sel.primary)) {
        target = m_sel.primary;
        SceneObjectPtr o = current(target);
        switch (o->kind) {
        case ObjectKind::Plane: kind = QStringLiteral("plane"); title = tr("Section plane"); m = readPlane(*o); break;
        case ObjectKind::Measurement: {
            auto* md = o->as<MeasurementData>();
            if (md && md->torsionEditor && md->type == MeasureType::Dihedral && md->refs.size() == 4) {
                kind = QStringLiteral("torsion");
                title = tr("Dihedral angle");
                m = readTorsion(*o);
            } else {
                kind = QStringLiteral("measurement");
                title = md && md->type == MeasureType::Distance ? tr("Distance") : md && md->type == MeasureType::Angle ? tr("Angle") : tr("Dihedral");
                m = readMeasurement(*o);
            }
            break;
        }
        case ObjectKind::Orbital: kind = QStringLiteral("orbital"); title = tr("Orbital"); m = readOrbital(*o); break;
        case ObjectKind::NodalSurfaces: {
            auto* nd = o->as<NodalData>();
            SceneObjectPtr orb = nd ? current(nd->orbital) : nullptr;
            if (orb && orb->as<OrbitalData>()) {
                kind = QStringLiteral("orbital");
                title = tr("Orbital");
                m = readOrbital(*orb);
                target = orb->id;
            } else {
                kind = QStringLiteral("object");
                title = o->name;
                m = readGeneric(*o);
            }
            break;
        }
        case ObjectKind::Structure: {
            kind = QStringLiteral("structure");
            auto* sd = o->as<StructureData>();
            title = sd && sd->structure && sd->structure->crystal ? tr("Crystal") : tr("Structure");
            m = readStructure(*o);
            break;
        }
        default:
            kind = o->kind == ObjectKind::UnitCell ? QStringLiteral("unitcell")
                 : o->kind == ObjectKind::Annotation ? QStringLiteral("annotation")
                 : o->kind == ObjectKind::Nucleus ? QStringLiteral("nucleus")
                 : o->kind == ObjectKind::Axes ? QStringLiteral("axes")
                 : QStringLiteral("object");
            title = o->kind == ObjectKind::UnitCell ? tr("Unit cell")
                  : o->kind == ObjectKind::Annotation ? tr("Annotation")
                  : o->kind == ObjectKind::Nucleus ? tr("Nucleus")
                  : o->kind == ObjectKind::Axes ? tr("Axes")
                  : o->name;
            m = readGeneric(*o);
            break;
        }
        m["name"] = o->name;
        m["visible"] = o->visible;
        m["objectId"] = QVariant::fromValue<quint64>(o->id);
    } else {
        kind = QStringLiteral("scene");
        title = tr("Scene");
    }
    // render settings are available to every inspector that shows lighting
    const QVariantMap r = readRender();
    for (auto it = r.begin(); it != r.end(); ++it) m.insert(it.key(), it.value());
    m["pendingMode"] = pendingKind();
    m_inspectTarget = target;
    m_inspectorKind = kind;
    m_inspectorTitle = title;
    m_inspector = m;
    emit inspectorChanged();
}

// ============================================================================ readers
QVariantMap AppController::readRender() const {
    const RenderSettings& r = m_pendingRender ? *m_pendingRender : m_doc->render;
    QVariantMap m;
    m["render.background"] = backgroundKey(r.background);
    m["render.backgroundChoices"] = QVariantList{choice(QStringLiteral("graphite"), tr("Graphite studio")), choice(QStringLiteral("silver"), tr("Silver studio")),
                                                  choice(QStringLiteral("midnight"), tr("Midnight"))};
    m["render.showGrid"] = r.showGrid;
    m["render.groundShadow"] = r.groundShadow;
    m["render.aoStrength"] = r.aoStrength;
    m["render.exposure"] = r.exposure;
    m["render.lighting"] = r.lighting == LightingModel::PathTraced ? QStringLiteral("pathtraced") : QStringLiteral("raster");
    m["render.lightingChoices"] = QVariantList{choice(QStringLiteral("raster"), tr("Raster (GPU)")), choice(QStringLiteral("pathtraced"), tr("Path traced"))};
    m["render.environment"] = r.environment;
    m["render.environmentChoices"] = QVariantList{choice(QStringLiteral("studio-dark"), tr("Studio (dark)")), choice(QStringLiteral("studio-light"), tr("Studio (light)")),
                                                   choice(QStringLiteral("soft-dome"), tr("Soft dome"))};
    m["render.intensity"] = r.lightIntensity;
    m["render.softness"] = r.lightSoftness;
    m["render.samples"] = r.stillSamples;
    m["render.denoise"] = r.denoise;
    m["render.adaptive"] = r.adaptive;
    m["render.showLabels"] = r.showLabels;
    return m;
}

QVariantMap AppController::readGeneric(const SceneObject& o) const {
    QVariantMap m;
    m["childCount"] = int(m_doc->children(o.id).size());
    m["kindName"] = objectKindKey(o.kind);
    if (auto* a = o.as<AxesData>()) { m["axesLength"] = a->length; m["axesLabels"] = a->labels; }
    if (auto* u = o.as<UnitCellData>()) {
        m["cellI"] = u->cell[0];
        m["cellJ"] = u->cell[1];
        m["cellK"] = u->cell[2];
        m["color"] = hexColor(u->color);
        m["lineWidth"] = u->lineWidth;
        SceneObjectPtr so = current(u->structure);
        auto* sd = so ? so->as<StructureData>() : nullptr;
        if (sd && sd->structure && sd->structure->crystal) {
            const CrystalInfo& c = *sd->structure->crystal;
            const CellParams& p = c.cell.params();
            m["cellMax"] = QVariantList{c.rep[0] - 1, c.rep[1] - 1, c.rep[2] - 1};
            m["latticeText"] = tr("a = %1 \u00C5, b = %2 \u00C5, c = %3 \u00C5").arg(p.a, 0, 'f', 4).arg(p.b, 0, 'f', 4).arg(p.c, 0, 'f', 4);
            m["anglesText"] = tr("\u03B1 = %1\u00B0, \u03B2 = %2\u00B0, \u03B3 = %3\u00B0").arg(p.alpha, 0, 'f', 2).arg(p.beta, 0, 'f', 2).arg(p.gamma, 0, 'f', 2);
            m["volume"] = c.cell.volume();
        }
    }
    if (auto* a = o.as<AnnotationData>()) {
        m["text"] = a->text;
        m["color"] = hexColor(a->color);
        m["anchored"] = a->anchoredToAtom;
        if (a->anchoredToAtom)
            if (const Structure* st = m_doc->structure(a->atom.structure))
                if (const Atom* at = st->atom(a->atom.atom)) m["anchorText"] = atomDisplayName(*at);
    }
    if (auto* n = o.as<NucleusData>()) {
        m["z"] = n->z;
        m["a"] = n->a;
        m["element"] = elementSymbol(n->z);
        m["showComposition"] = n->showComposition;
        m["isotope"] = isotopeLabel(n->z, n->a);
        IsotopeInfo ii = isotopeInfo(n->z, n->a);
        m["isotopeNote"] = ii.note;
        m["radiusFm"] = nuclearRadiusFm(n->a);
        m["neutrons"] = n->a - n->z;
        QVariantList iso;
        for (int a : knownIsotopes(n->z)) iso.append(choice(QString::number(a), isotopeLabel(n->z, a)));
        if (iso.isEmpty()) iso.append(choice(QString::number(n->a), isotopeLabel(n->z, n->a)));
        m["isotopeChoices"] = iso;
    }
    return m;
}

QVariantMap AppController::readPlane(const SceneObject& o) const {
    const PlaneData* p = o.as<PlaneData>();
    QVariantMap m;
    if (!p) return m;
    m["useMiller"] = p->useMiller;
    m["h"] = p->hkl.h;
    m["k"] = p->hkl.k;
    m["l"] = p->hkl.l;
    m["nx"] = p->normal.x;
    m["ny"] = p->normal.y;
    m["nz"] = p->normal.z;
    m["offset"] = p->offset;
    m["offsetNm"] = p->offset * 0.1;
    m["clip"] = clipSideKey(p->clip);
    m["clipChoices"] = QVariantList{choice(QStringLiteral("none"), tr("None")), choice(QStringLiteral("positive"), tr("Positive side")),
                                     choice(QStringLiteral("negative"), tr("Negative side"))};
    m["showPlane"] = p->showPlane;
    m["color"] = hexColor(p->color);
    m["colorName"] = colorName(p->color);
    m["colorChoices"] = colorChoices();
    m["opacity"] = p->opacity;
    m["extent"] = planeExtentKey(p->extent);
    m["extentChoices"] = QVariantList{choice(QStringLiteral("unitcell"), tr("Unit cell")), choice(QStringLiteral("supercell"), tr("Supercell")),
                                       choice(QStringLiteral("viewport"), tr("Viewport"))};
    m["highlightSites"] = p->highlightSites;
    m["highlightTolerance"] = p->highlightTolerance;
    m["planeLabel"] = p->useMiller ? p->hkl.text() : tr("custom normal");

    SceneObjectPtr so = current(p->structure);
    auto* sd = so ? so->as<StructureData>() : nullptr;
    const Structure* st = sd ? sd->structure.get() : nullptr;
    const double dPlane = dot(p->normal, p->anchor) + p->offset;
    double lo = -10, hi = 10;
    if (st && st->crystal) {
        const CrystalInfo& c = *st->crystal;
        m["hasLattice"] = true;
        if (p->useMiller) m["spacing"] = c.cell.dSpacing(p->hkl);
        Lattice SL = c.supercell();
        lo = 1e30; hi = -1e30;
        for (int i = 0; i < 8; ++i) {
            Vec3 corner = SL.toCartesian({double(i & 1), double((i >> 1) & 1), double((i >> 2) & 1)});
            double s = dot(p->normal, corner) - dot(p->normal, p->anchor);
            lo = std::min(lo, s);
            hi = std::max(hi, s);
        }
        // section area inside the outlined conventional cell (or the cell containing the plane point)
        int idx[3] = {0, 0, 0};
        bool found = false;
        for (ObjectId id : m_doc->objectsOfKind(ObjectKind::UnitCell)) {
            SceneObjectPtr uo = current(id);
            auto* u = uo ? uo->as<UnitCellData>() : nullptr;
            if (u && u->structure == p->structure) { for (int t = 0; t < 3; ++t) idx[t] = u->cell[t]; found = true; break; }
        }
        if (!found) {
            Vec3 f = c.cell.toFractional(p->anchor + p->normal * p->offset);
            idx[0] = std::clamp(int(std::floor(f.x)), 0, c.rep[0] - 1);
            idx[1] = std::clamp(int(std::floor(f.y)), 0, c.rep[1] - 1);
            idx[2] = std::clamp(int(std::floor(f.z)), 0, c.rep[2] - 1);
        }
        Vec3 origin = c.cell.toCartesian({double(idx[0]), double(idx[1]), double(idx[2])});
        auto poly = planeCellPolygon(origin, c.cell.vectorA(), c.cell.vectorB(), c.cell.vectorC(), p->normal, dPlane);
        m["area"] = poly.size() >= 3 ? polygonArea(poly) : 0.0;
    } else if (st) {
        m["hasLattice"] = false;
        Box3 b = st->bounds(1.0);
        lo = 1e30; hi = -1e30;
        for (int i = 0; i < 8; ++i) {
            Vec3 corner{(i & 1) ? b.hi.x : b.lo.x, (i & 2) ? b.hi.y : b.lo.y, (i & 4) ? b.hi.z : b.lo.z};
            double s = dot(p->normal, corner) - dot(p->normal, p->anchor);
            lo = std::min(lo, s);
            hi = std::max(hi, s);
        }
    }
    if (st) {
        int on = 0;
        for (const Atom& a : st->atoms)
            if (std::abs(dot(p->normal, a.pos) - dPlane) <= p->highlightTolerance) ++on;
        m["sitesOnPlane"] = on;
    }
    m["offsetMinNm"] = lo * 0.1;
    m["offsetMaxNm"] = hi * 0.1;
    return m;
}

QVariantMap AppController::readTorsion(const SceneObject& o) const {
    const MeasurementData* md = o.as<MeasurementData>();
    QVariantMap m;
    if (!md || md->refs.size() != 4) return m;
    const ObjectId sid = md->refs[0].structure;
    SceneObjectPtr so = current(sid);
    auto* sd = so ? so->as<StructureData>() : nullptr;
    const Structure* st = sd ? sd->structure.get() : nullptr;
    const Structure* committed = m_doc->structure(sid);
    if (!st || !committed) return m;
    m["structureId"] = QVariant::fromValue<quint64>(sid);
    QVariantList ids, labels;
    const Atom* A[4] = {};
    bool ok = true;
    for (int i = 0; i < 4; ++i) {
        A[i] = st->atom(md->refs[i].atom);
        ok &= A[i] != nullptr;
        ids.append(md->refs[i].atom);
        labels.append(A[i] ? atomDisplayName(*A[i]) : tr("missing"));
    }
    m["atomIds"] = ids;
    m["atomLabels"] = labels;
    QVariantList choices;
    if (st->atoms.size() <= 4000) {
        for (const Atom& a : st->atoms) choices.append(QVariantMap{{"value", a.id}, {"text", atomDisplayName(a)}});
    } else {
        for (int i = 0; i < 4; ++i)
            if (A[i]) choices.append(QVariantMap{{"value", A[i]->id}, {"text", atomDisplayName(*A[i])}});
    }
    m["atomChoices"] = choices;
    m["lockLengths"] = md->lockLengths;
    m["showReference"] = md->showReference;
    if (!ok) { m["error"] = tr("A referenced atom no longer exists."); return m; }
    MeasureResult cur = measureDihedral(A[0]->pos, A[1]->pos, A[2]->pos, A[3]->pos);
    m["angle"] = cur.ok ? cur.value : 0.0;
    m["angleDefined"] = cur.ok;
    if (!cur.ok) m["angleError"] = cur.error;
    const Atom* C[4] = {committed->atom(md->refs[0].atom), committed->atom(md->refs[1].atom), committed->atom(md->refs[2].atom), committed->atom(md->refs[3].atom)};
    if (C[0] && C[1] && C[2] && C[3]) {
        MeasureResult orig = measureDihedral(C[0]->pos, C[1]->pos, C[2]->pos, C[3]->pos);
        m["originalAngle"] = orig.ok ? orig.value : 0.0;
    }
    QVariantList bonds;
    static const char* names[3] = {"A1 \u2013 A2", "A2 \u2013 A3", "A3 \u2013 A4"};
    for (int i = 0; i < 3; ++i) {
        double len = length(A[i + 1]->pos - A[i]->pos);
        const Bond* b = st->findBond(A[i]->id, A[i + 1]->id);
        bonds.append(QVariantMap{{"label", QString::fromUtf8(names[i])}, {"value", len}, {"bonded", b != nullptr}, {"index", i}});
    }
    m["bondLengths"] = bonds;
    TorsionSide side = torsionMovingSide(*st, A[1]->id, A[2]->id);
    m["ringBlocked"] = !side.ok;
    if (!side.ok) m["blockReason"] = side.error;
    m["movingAtoms"] = int(side.moving.size());
    auto clashes = findClashes(*st);
    m["clashCount"] = int(clashes.size());
    m["clashText"] = clashes.empty() ? tr("No close contacts") : clashes.front().text;
    // constraint residuals for the structure (pending preview)
    auto res = evaluateConstraints(*m_doc, sid, st);
    QVariantList rl;
    for (auto& r : res)
        rl.append(QVariantMap{{"name", r.name}, {"target", r.target}, {"value", r.value}, {"satisfied", r.satisfied}, {"defined", r.defined}});
    m["constraints"] = rl;
    return m;
}

QVariantMap AppController::readMeasurement(const SceneObject& o) const {
    const MeasurementData* md = o.as<MeasurementData>();
    QVariantMap m;
    if (!md) return m;
    m["type"] = measureTypeKey(md->type);
    QVariantList labels;
    bool periodic = false;
    for (const AtomRef& r : md->refs) {
        const Structure* st = m_doc->structure(r.structure);
        periodic |= st && st->isPeriodic();
        const Atom* a = st ? st->atom(r.atom) : nullptr;
        labels.append(a ? atomDisplayName(*a) : tr("missing"));
    }
    m["atomLabels"] = labels;
    m["periodic"] = periodic;
    m["minimumImage"] = md->minimumImage;
    MeasureResult r = evaluateMeasurement(*m_doc, *md);
    m["valueText"] = formatMeasurement(md->type, r);
    m["value"] = r.value;
    m["defined"] = r.ok;
    m["error"] = r.error;
    m["unit"] = md->type == MeasureType::Distance ? QStringLiteral("\u00C5") : QStringLiteral("\u00B0");
    m["pinned"] = md->pinned;
    m["constraint"] = md->constraint;
    m["target"] = md->target;
    m["tolerance"] = md->tolerance;
    m["note"] = md->note;
    return m;
}

QVariantMap AppController::readOrbital(const SceneObject& o) const {
    const OrbitalData* od = o.as<OrbitalData>();
    QVariantMap m;
    if (!od) return m;
    OrbitalId id{od->n, od->l, od->m};
    m["orbitalObject"] = QVariant::fromValue<quint64>(o.id);
    m["state"] = orbitalKey(id);
    QVariantList states;
    for (const OrbitalId& s : allowedOrbitals(4)) states.append(choice(orbitalKey(s), orbitalLabel(s)));
    m["stateChoices"] = states;
    m["n"] = od->n;
    m["l"] = od->l;
    m["m"] = od->m;
    m["ruleText"] = quantumRuleText();
    m["zEff"] = od->zEff;
    m["rep"] = orbitalRepKey(od->rep);
    m["repChoices"] = QVariantList{choice(QStringLiteral("volumetric"), tr("Volumetric (density)")), choice(QStringLiteral("isosurface"), tr("Isosurface (\u03C8)")),
                                    choice(QStringLiteral("points"), tr("Probability points")), choice(QStringLiteral("slice"), tr("Slice plane"))};
    m["isovalue"] = od->isovalue;
    // slider range: up to the peak |ψ| of the sampled grid (a0^-3/2)
    static std::map<std::tuple<int, int, int, double>, double> peakCache;
    double& peak = peakCache[{od->n, od->l, od->m, od->zEff}];
    if (peak <= 0) {
        double half = enclosingRadius(od->n, od->l, od->zEff, 0.999) * 1.1;
        OrbitalGrid g = evaluateGrid(id, od->zEff, 64, half);
        peak = g.maxAbs;
    }
    m["isoMax"] = peak > 0 ? peak : 0.05;
    m["isoUnit"] = QStringLiteral("a\u2080\u207B\u00B3\u2044\u00B2");
    m["opacity"] = od->opacity;
    m["phasePositive"] = hexColor(od->phasePositive);
    m["phaseNegative"] = hexColor(od->phaseNegative);
    m["showNodes"] = od->showNodes;
    m["showNodalPlanes"] = od->showNodalPlanes;
    m["showRadialNodes"] = od->showRadialNodes;
    m["showNodalLines"] = od->showNodalLines;
    int planes = 0, cones = 0;
    auto surfaces = nodalSurfaces(id, od->zEff);
    for (auto& s : surfaces) {
        if (s.type == NodalSurface::Plane) ++planes;
        if (s.type == NodalSurface::Cone) ++cones;
    }
    m["nodalPlaneCount"] = planes;
    m["nodalConeCount"] = cones;
    m["radialNodeCount"] = od->n - od->l - 1;
    int lines = 0;
    for (int i = 0; i < planes; ++i) lines += i;
    m["nodalLineCount"] = lines;
    m["gridResolution"] = od->gridResolution;
    m["sliceOffset"] = od->sliceOffset;
    // physics info (exact hydrogen-like values)
    const double eH = -od->zEff * od->zEff / (2.0 * od->n * od->n);
    m["energyHartree"] = eH;
    m["energyEv"] = eH * kHartreeInEv;
    m["meanRadius"] = (3.0 * od->n * od->n - od->l * (od->l + 1.0)) / (2.0 * od->zEff);   // <r> in a0
    QStringList rn;
    for (double r : radialNodes(od->n, od->l, od->zEff)) rn << QStringLiteral("%1").arg(r, 0, 'f', 3);
    m["radialNodesText"] = rn.isEmpty() ? tr("none") : rn.join(QStringLiteral(", ")) + QStringLiteral(" a\u2080");
    m["referenceNote"] = od->referenceNote;
    m["isolatedReference"] = od->isolatedReference;
    return m;
}

QVariantMap AppController::readStructure(const SceneObject& o) const {
    const StructureData* sd = o.as<StructureData>();
    QVariantMap m;
    if (!sd || !sd->structure) return m;
    const Structure& s = *sd->structure;
    const QLocale loc = QLocale::system();
    m["rep"] = representationKey(sd->rep);
    m["repChoices"] = QVariantList{choice(QStringLiteral("ballstick"), tr("Ball and stick")), choice(QStringLiteral("spacefill"), tr("Space filling")),
                                    choice(QStringLiteral("sticks"), tr("Sticks")), choice(QStringLiteral("wireframe"), tr("Wireframe")),
                                    choice(QStringLiteral("surface"), tr("Molecular surface")), choice(QStringLiteral("ribbon"), tr("Ribbon"))};
    m["colors"] = colorSchemeKey(sd->colors);
    m["colorChoices"] = QVariantList{choice(QStringLiteral("studio"), tr("Studio")), choice(QStringLiteral("cpk"), tr("CPK (Jmol)")),
                                      choice(QStringLiteral("uniform"), tr("Uniform")), choice(QStringLiteral("charge"), tr("Formal charge"))};
    m["atomScale"] = sd->atomScale;
    m["bondRadius"] = sd->bondRadius;
    m["showAtoms"] = sd->showAtoms;
    m["showBonds"] = sd->showBonds;
    m["showBoundaryImages"] = sd->showBoundaryImages;
    m["uniformColor"] = hexColor(sd->uniformColor);
    m["roughness"] = sd->roughness;
    m["metallic"] = sd->metallic;
    m["formula"] = s.formula();
    m["atoms"] = loc.toString(qlonglong(s.atoms.size()));
    m["bonds"] = loc.toString(qlonglong(s.bonds.size()));
    m["mass"] = s.molecularMass();
    m["kindText"] = s.kind == StructureKind::Crystal ? tr("Periodic crystal") : s.kind == StructureKind::Particle ? tr("Finite particle")
                  : s.kind == StructureKind::Biomolecule ? tr("Biomolecule") : tr("Molecule");
    m["source"] = s.sourceFormat;
    m["connectivityInferred"] = s.connectivityInferred;
    m["warnings"] = s.warnings;
    m["isMolecule"] = s.kind == StructureKind::Molecule || s.kind == StructureKind::Biomolecule;
    m["isCrystal"] = s.crystal.has_value();
    if (s.crystal) {
        const CrystalInfo& c = *s.crystal;
        const CellParams& p = c.cell.params();
        m["a"] = p.a; m["b"] = p.b; m["c"] = p.c;
        m["alpha"] = p.alpha; m["beta"] = p.beta; m["gamma"] = p.gamma;
        m["repA"] = c.rep[0]; m["repB"] = c.rep[1]; m["repC"] = c.rep[2];
        m["spaceGroup"] = spaceGroupLabel(c);
        m["symmetryValid"] = c.symmetryValid;
        m["symmetryNote"] = c.symmetryNote;
        m["periodic"] = c.periodic;
        m["basisSites"] = int(c.basis.size());
        m["volume"] = c.cell.volume();
        m["estimateMB"] = double(estimateSupercellBytes(c, c.rep[0], c.rep[1], c.rep[2])) / (1024.0 * 1024.0);
    }
    return m;
}

QVariantMap AppController::readAtoms() const {
    QVariantMap m;
    const size_t na = m_sel.atomCount(), nb = m_sel.bondCount();
    m["atomCount"] = int(na);
    m["bondCount"] = int(nb);
    m["scope"] = m_atomPending.scope;
    m["scopeChoices"] = QVariantList{choice(QStringLiteral("site"), tr("This site only")), choice(QStringLiteral("equivalent"), tr("All equivalent sites"))};
    ObjectId sid = kNoObject;
    std::vector<AtomId> ids;
    for (auto& [s, set] : m_sel.atoms)
        if (!set.empty()) { sid = s; ids.assign(set.begin(), set.end()); break; }
    if (!sid)
        for (auto& [s, set] : m_sel.bonds)
            if (!set.empty()) { sid = s; break; }
    SceneObjectPtr so = current(sid);
    auto* sd = so ? so->as<StructureData>() : nullptr;
    const Structure* st = sd ? sd->structure.get() : nullptr;
    m["structureId"] = QVariant::fromValue<quint64>(sid);
    m["isCrystal"] = st && st->crystal.has_value();
    if (!st) { m["title"] = tr("Selection"); return m; }
    if (na == 1) {
        const Atom* a = st->atom(ids.front());
        if (a) {
            m["title"] = tr("Atom");
            m["label"] = atomDisplayName(*a);
            m["element"] = elementSymbol(a->z);
            m["elementName"] = elementName(a->z);
            m["z"] = a->z;
            m["x"] = a->pos.x; m["y"] = a->pos.y; m["z_"] = a->pos.z;
            m["charge"] = a->charge;
            m["isotope"] = a->isotope;
            m["frozen"] = a->frozen;
            m["siteLabel"] = a->label;
            m["occupancy"] = a->occupancy;
            int idx = st->indexOf(a->id);
            m["neighbors"] = idx >= 0 ? int(st->neighbors(idx).size()) : 0;
            m["valence"] = idx >= 0 ? bondValenceSum(*st, idx) : 0;
            m["mass"] = element(a->z).mass;
            m["covalent"] = element(a->z).covalent;
            m["vdw"] = element(a->z).vdw;
            if (!a->resName.isEmpty()) m["residue"] = QStringLiteral("%1 %2%3").arg(a->resName).arg(a->resSeq).arg(a->chain.isEmpty() ? QString() : QStringLiteral(" (") + a->chain + QStringLiteral(")"));
        }
    } else if (na > 1) {
        m["title"] = tr("%n atoms", nullptr, int(na));
        std::map<int, int> counts;
        Vec3 c;
        int n = 0;
        for (AtomId id : ids)
            if (const Atom* a = st->atom(id)) { counts[a->z]++; c = c + a->pos; ++n; }
        QStringList parts;
        for (auto& [z, k] : counts) parts << QStringLiteral("%1 \u00D7%2").arg(elementSymbol(z)).arg(k);
        m["composition"] = parts.join(QStringLiteral(", "));
        if (n) { c = c / double(n); m["cx"] = c.x; m["cy"] = c.y; m["cz"] = c.z; }
        m["element"] = counts.size() == 1 ? elementSymbol(counts.begin()->first) : QString();
    } else {
        m["title"] = nb == 1 ? tr("Bond") : tr("%n bonds", nullptr, int(nb));
    }
    if (nb == 1) {
        BondId bid = *m_sel.bonds.begin()->second.begin();
        int bi = st->bondIndexOf(bid);
        if (bi >= 0) {
            const Bond& b = st->bonds[bi];
            const Atom* a1 = st->atom(b.a);
            const Atom* a2 = st->atom(b.b);
            if (a1 && a2) {
                m["bondText"] = QStringLiteral("%1 \u2013 %2").arg(atomDisplayName(*a1), atomDisplayName(*a2));
                m["bondLength"] = length(st->bondEndB(b) - a1->pos);
                m["bondOrder"] = bondOrderName(b.order);
                m["bondInferred"] = b.inferred;
                m["bondPeriodic"] = b.periodic();
            }
        }
    }
    if (m_atomPending.element) m["element"] = elementSymbol(*m_atomPending.element);
    return m;
}

QVariantList AppController::elementChoices() const {
    QVariantList l;
    for (int z = 1; z <= 118; ++z) l.append(QVariantMap{{"value", elementSymbol(z)}, {"text", QStringLiteral("%1  %2").arg(elementSymbol(z), elementName(z))}});
    return l;
}

// ============================================================================ writers
bool AppController::writeField(const QString& key, const QVariant& v) {
    // ---------------------------------------------------------------- render settings
    if (key.startsWith(QLatin1String("render."))) {
        RenderSettings& r = pendingRender();
        const QString k = key.mid(7);
        if (k == QLatin1String("background")) r.background = backgroundFromKey(v.toString());
        else if (k == QLatin1String("showGrid")) r.showGrid = v.toBool();
        else if (k == QLatin1String("groundShadow")) r.groundShadow = v.toBool();
        else if (k == QLatin1String("aoStrength")) r.aoStrength = std::clamp(v.toDouble(), 0.0, 2.0);
        else if (k == QLatin1String("exposure")) r.exposure = std::clamp(v.toDouble(), 0.1, 4.0);
        else if (k == QLatin1String("lighting")) r.lighting = v.toString() == QLatin1String("pathtraced") ? LightingModel::PathTraced : LightingModel::Raster;
        else if (k == QLatin1String("environment")) r.environment = v.toString();
        else if (k == QLatin1String("intensity")) r.lightIntensity = std::clamp(v.toDouble(), 0.0, 4.0);
        else if (k == QLatin1String("softness")) r.lightSoftness = std::clamp(v.toDouble(), 0.0, 1.0);
        else if (k == QLatin1String("samples")) r.stillSamples = std::clamp(v.toInt(), 1, 65536);
        else if (k == QLatin1String("denoise")) r.denoise = v.toBool();
        else if (k == QLatin1String("adaptive")) r.adaptive = v.toBool();
        else if (k == QLatin1String("showLabels")) r.showLabels = v.toBool();
        else return false;
        m_pendingText = tr("Change render settings");
        return true;
    }
    // ---------------------------------------------------------------- atoms selection
    if (m_inspectorKind == QLatin1String("atoms")) {
        ObjectId sid = m_inspector.value(QStringLiteral("structureId")).toULongLong();
        if (key == QLatin1String("element")) {
            int z = elementFromSymbol(v.toString());
            if (!z) { m_inspectorError = tr("Unknown element \u201C%1\u201D").arg(v.toString()); return false; }
            m_atomPending.element = z;
            m_pendingText = tr("Substitute with %1").arg(elementSymbol(z));
        } else if (key == QLatin1String("scope")) {
            m_atomPending.scope = v.toString();
        } else if (key == QLatin1String("x") || key == QLatin1String("y") || key == QLatin1String("z_")) {
            const Structure* st = m_doc->structure(sid);
            if (!st || m_sel.atomCount() != 1) return false;
            const Atom* a = st->atom(*m_sel.atoms.begin()->second.begin());
            if (!a) return false;
            Vec3 p = m_atomPending.pos.value_or(a->pos);
            (key == QLatin1String("x") ? p.x : key == QLatin1String("y") ? p.y : p.z) = v.toDouble();
            m_atomPending.pos = p;
            m_pendingText = tr("Move %1").arg(atomDisplayName(*a));
        } else if (key == QLatin1String("frozen") || key == QLatin1String("charge") || key == QLatin1String("isotope") || key == QLatin1String("siteLabel")) {
            // direct per-atom attributes (pending like the other atom edits)
            SceneObjectPtr so = current(sid);
            auto* sd = so ? so->as<StructureData>() : nullptr;
            if (!sd || !sd->structure) return false;
            auto ns = std::make_shared<Structure>(*sd->structure);
            for (auto& [s, set] : m_sel.atoms) {
                if (s != sid) continue;
                for (AtomId id : set)
                    if (Atom* a = ns->atomMut(id)) {
                        if (key == QLatin1String("frozen")) a->frozen = v.toBool();
                        else if (key == QLatin1String("charge")) a->charge = v.toInt();
                        else if (key == QLatin1String("isotope")) a->isotope = std::max(0, v.toInt());
                        else a->label = v.toString();
                    }
            }
            ns->finalize();
            previewStructureEdit(sid, ns);
            m_pendingText = tr("Edit atom properties");
            return true;
        } else {
            return false;
        }
        previewAtomPending();
        return true;
    }
    if (!m_inspectTarget) return false;
    SceneObjectPtr target = current(m_inspectTarget);
    if (!target) return false;
    // ---------------------------------------------------------------- common
    if (key == QLatin1String("name")) {
        const QString n = v.toString().trimmed();
        if (n.isEmpty() || n == target->name) return false;
        m_pendingText = tr("Rename %1 to %2").arg(target->name, n);
        return mutateObject(m_inspectTarget, [&](SceneObject& o) { o.name = n; return true; });
    }
    if (key == QLatin1String("visible")) {
        m_pendingText = v.toBool() ? tr("Show %1").arg(target->name) : tr("Hide %1").arg(target->name);
        return mutateObject(m_inspectTarget, [&](SceneObject& o) { o.visible = v.toBool(); return true; });
    }
    // ---------------------------------------------------------------- plane
    if (target->kind == ObjectKind::Plane) {
        const PlaneData* p0 = target->as<PlaneData>();
        SceneObjectPtr so = current(p0->structure);
        auto* sd = so ? so->as<StructureData>() : nullptr;
        const Structure* st = sd ? sd->structure.get() : nullptr;
        if (key == QLatin1String("h") || key == QLatin1String("k") || key == QLatin1String("l")) {
            Miller hkl = p0->hkl;
            (key == QLatin1String("h") ? hkl.h : key == QLatin1String("k") ? hkl.k : hkl.l) = v.toInt();
            if (hkl.isZero()) { m_inspectorError = tr("(000) does not define a plane; the previous indices are kept."); return false; }
            if (!st || !st->crystal) { m_inspectorError = tr("Miller indices need a crystal lattice."); return false; }
            const Vec3 n = st->crystal->cell.planeNormal(hkl);
            const QString oldName = QStringLiteral("Plane ") + p0->hkl.text();
            m_pendingText = tr("Set plane %1").arg(hkl.text());
            return mutateObject(m_inspectTarget, [&](SceneObject& o) {
                auto* p = o.asMut<PlaneData>();
                p->hkl = hkl;
                p->useMiller = true;
                p->normal = n;
                if (o.name == oldName) o.name = QStringLiteral("Plane ") + hkl.text();
                return true;
            });
        }
        if (key == QLatin1String("nx") || key == QLatin1String("ny") || key == QLatin1String("nz")) {
            Vec3 n = p0->normal;
            (key == QLatin1String("nx") ? n.x : key == QLatin1String("ny") ? n.y : n.z) = v.toDouble();
            if (length(n) < 1e-9) { m_inspectorError = tr("The normal cannot be the zero vector."); return false; }
            n = normalize(n);
            bool keepMiller = p0->useMiller && st && st->crystal && length(st->crystal->cell.planeNormal(p0->hkl) - n) < 1e-6;
            m_pendingText = tr("Set plane normal");
            return mutateObject(m_inspectTarget, [&](SceneObject& o) {
                auto* p = o.asMut<PlaneData>();
                p->normal = n;
                p->useMiller = keepMiller;
                return true;
            });
        }
        if (key == QLatin1String("offsetNm") || key == QLatin1String("offset")) {
            double off = key == QLatin1String("offsetNm") ? v.toDouble() * 10.0 : v.toDouble();
            if (!std::isfinite(off)) return false;
            m_pendingText = tr("Move section plane");
            return mutateObject(m_inspectTarget, [&](SceneObject& o) { o.asMut<PlaneData>()->offset = off; return true; });
        }
        return mutateObject(m_inspectTarget, [&](SceneObject& o) {
            auto* p = o.asMut<PlaneData>();
            if (key == QLatin1String("clip")) { p->clip = clipSideFromKey(v.toString()); m_pendingText = tr("Set clip side"); }
            else if (key == QLatin1String("showPlane")) { p->showPlane = v.toBool(); m_pendingText = p->showPlane ? tr("Show plane") : tr("Hide plane"); }
            else if (key == QLatin1String("color")) { if (!parseHex(v, p->color)) return false; m_pendingText = tr("Change plane color"); }
            else if (key == QLatin1String("opacity")) { p->opacity = std::clamp(v.toDouble(), 0.0, 1.0); m_pendingText = tr("Change plane opacity"); }
            else if (key == QLatin1String("extent")) { p->extent = planeExtentFromKey(v.toString()); m_pendingText = tr("Change plane extent"); }
            else if (key == QLatin1String("highlightSites")) { p->highlightSites = v.toBool(); m_pendingText = tr("Toggle site highlight"); }
            else if (key == QLatin1String("highlightTolerance")) { p->highlightTolerance = std::clamp(v.toDouble(), 0.01, 3.0); m_pendingText = tr("Change highlight tolerance"); }
            else return false;
            return true;
        });
    }
    // ---------------------------------------------------------------- torsion / measurement
    if (target->kind == ObjectKind::Measurement) {
        const MeasurementData* md = target->as<MeasurementData>();
        if (m_inspectorKind == QLatin1String("torsion")) {
            m_torsionPending.meas = m_inspectTarget;
            if (key == QLatin1String("angle")) {
                double a = wrapDegrees(v.toDouble());
                m_torsionPending.angle = a;
                m_pendingText = tr("Set %1 to %2\u00B0").arg(target->name).arg(a, 0, 'f', 1);
                previewTorsionPending();
                return true;
            }
            if (key.startsWith(QLatin1String("bond"))) {
                if (md->lockLengths) { m_inspectorError = tr("Bond lengths are locked. Turn off Lock lengths to edit them."); return false; }
                int i = key.mid(4).toInt();
                double len = v.toDouble();
                if (i < 0 || i > 2 || !(len > 0.3 && len < 5.0)) { m_inspectorError = tr("Bond length must be between 0.3 and 5 \u00C5."); return false; }
                m_torsionPending.bond[i] = len;
                m_pendingText = tr("Edit bond lengths of %1").arg(target->name);
                previewTorsionPending();
                return true;
            }
            if (key.startsWith(QLatin1String("atom"))) {
                int i = key.mid(4).toInt() - 1;
                AtomId id = v.toUInt();
                if (i < 0 || i > 3) return false;
                const Structure* st = m_doc->structure(md->refs[0].structure);
                if (!st || !st->atom(id)) return false;
                MeasurementData nm = *md;
                nm.refs[i].atom = id;
                for (int a = 0; a < 4; ++a)
                    for (int b = a + 1; b < 4; ++b)
                        if (nm.refs[a].atom == nm.refs[b].atom) { m_inspectorError = tr("The four atoms must be different."); return false; }
                m_torsionPending.angle.reset();
                for (auto& b : m_torsionPending.bond) b.reset();
                m_pendingText = tr("Change torsion atoms");
                bool ok = mutateObject(m_inspectTarget, [&](SceneObject& o) { *o.asMut<MeasurementData>() = nm; return true; });
                previewTorsionPending();
                return ok;
            }
            if (key == QLatin1String("lockLengths") || key == QLatin1String("showReference")) {
                bool ok = mutateObject(m_inspectTarget, [&](SceneObject& o) {
                    auto* m = o.asMut<MeasurementData>();
                    if (key == QLatin1String("lockLengths")) {
                        m->lockLengths = v.toBool();
                        if (m->lockLengths) for (auto& b : m_torsionPending.bond) b.reset();
                    } else {
                        m->showReference = v.toBool();
                    }
                    return true;
                });
                if (m_pendingText.isEmpty()) m_pendingText = tr("Edit %1").arg(target->name);
                previewTorsionPending();
                return ok;
            }
            return false;
        }
        return mutateObject(m_inspectTarget, [&](SceneObject& o) {
            auto* m = o.asMut<MeasurementData>();
            if (key == QLatin1String("minimumImage")) m->minimumImage = v.toBool();
            else if (key == QLatin1String("pinned")) m->pinned = v.toBool();
            else if (key == QLatin1String("constraint")) {
                m->constraint = v.toBool();
                if (m->constraint) {
                    MeasureResult r = evaluateMeasurement(*m_doc, *m);
                    if (!r.ok) { m_inspectorError = r.error; return false; }
                    if (m->target == 0) m->target = r.value;
                }
            }
            else if (key == QLatin1String("target")) m->target = v.toDouble();
            else if (key == QLatin1String("tolerance")) m->tolerance = std::max(1e-6, v.toDouble());
            else if (key == QLatin1String("note")) m->note = v.toString();
            else return false;
            m_pendingText = tr("Edit %1").arg(o.name);
            return true;
        });
    }
    // ---------------------------------------------------------------- orbital
    if (target->kind == ObjectKind::Orbital) {
        return mutateObject(m_inspectTarget, [&](SceneObject& o) {
            auto* od = o.asMut<OrbitalData>();
            const QString oldLabel = orbitalLabel({od->n, od->l, od->m});
            if (key == QLatin1String("state") || key == QLatin1String("n") || key == QLatin1String("l") || key == QLatin1String("m")) {
                OrbitalId id{od->n, od->l, od->m};
                if (key == QLatin1String("state")) {
                    if (!orbitalFromKey(v.toString(), id)) return false;
                } else {
                    (key == QLatin1String("n") ? id.n : key == QLatin1String("l") ? id.l : id.m) = v.toInt();
                    if (key == QLatin1String("n") && id.l >= id.n) id.l = id.n - 1;
                    if (std::abs(id.m) > id.l) id.m = 0;
                }
                if (!id.valid() || id.n > 4) { m_inspectorError = quantumRuleText(); return false; }
                od->n = id.n; od->l = id.l; od->m = id.m;
                if (o.name == oldLabel) o.name = orbitalLabel(id);
                od->showRadialNodes = od->showRadialNodes && (id.n - id.l - 1) > 0;
                m_pendingText = tr("Set orbital %1").arg(orbitalLabel(id));
            }
            else if (key == QLatin1String("rep")) { od->rep = orbitalRepFromKey(v.toString()); m_pendingText = tr("Change orbital representation"); }
            else if (key == QLatin1String("isovalue")) { double x = v.toDouble(); if (!(x > 0)) { m_inspectorError = tr("Isovalue must be positive."); return false; } od->isovalue = x; m_pendingText = tr("Set isovalue"); }
            else if (key == QLatin1String("opacity")) { od->opacity = std::clamp(v.toDouble(), 0.0, 1.0); m_pendingText = tr("Set orbital opacity"); }
            else if (key == QLatin1String("phasePositive")) { if (!parseHex(v, od->phasePositive)) { m_inspectorError = tr("Enter a colour as #RRGGBB."); return false; } m_pendingText = tr("Change phase color"); }
            else if (key == QLatin1String("phaseNegative")) { if (!parseHex(v, od->phaseNegative)) { m_inspectorError = tr("Enter a colour as #RRGGBB."); return false; } m_pendingText = tr("Change phase color"); }
            else if (key == QLatin1String("showNodes")) { od->showNodes = v.toBool(); m_pendingText = tr("Toggle nodes"); }
            else if (key == QLatin1String("showNodalPlanes")) { od->showNodalPlanes = v.toBool(); m_pendingText = tr("Toggle nodal planes"); }
            else if (key == QLatin1String("showRadialNodes")) { od->showRadialNodes = v.toBool(); m_pendingText = tr("Toggle radial nodes"); }
            else if (key == QLatin1String("showNodalLines")) { od->showNodalLines = v.toBool(); m_pendingText = tr("Toggle nodal lines"); }
            else if (key == QLatin1String("zEff")) { double z = v.toDouble(); if (!(z >= 1.0 && z <= 20.0)) { m_inspectorError = tr("Z must be between 1 and 20."); return false; } od->zEff = z; m_pendingText = tr("Set nuclear charge"); }
            else if (key == QLatin1String("gridResolution")) { od->gridResolution = std::clamp(v.toInt(), 48, std::max(256, activeRenderProfile().orbitalGrid[0])); m_pendingText = tr("Set grid resolution"); }
            else if (key == QLatin1String("sliceOffset")) { od->sliceOffset = v.toDouble(); m_pendingText = tr("Move slice"); }
            else return false;
            return true;
        });
    }
    // ---------------------------------------------------------------- structure
    if (target->kind == ObjectKind::Structure) {
        const StructureData* sd0 = target->as<StructureData>();
        const Structure* committed = m_doc->structure(m_inspectTarget);
        if (committed && committed->crystal &&
            (key == QLatin1String("a") || key == QLatin1String("b") || key == QLatin1String("c") || key == QLatin1String("alpha") ||
             key == QLatin1String("beta") || key == QLatin1String("gamma"))) {
            CellParams p = m_structurePending.cell.value_or(committed->crystal->cell.params());
            double x = v.toDouble();
            if (key == QLatin1String("a")) p.a = x;
            else if (key == QLatin1String("b")) p.b = x;
            else if (key == QLatin1String("c")) p.c = x;
            else if (key == QLatin1String("alpha")) p.alpha = x;
            else if (key == QLatin1String("beta")) p.beta = x;
            else p.gamma = x;
            QString why;
            if (!Lattice::validParams(p, &why)) { m_inspectorError = why; return false; }
            m_structurePending.cell = p;
            m_pendingText = tr("Edit cell parameters");
            previewStructurePending(m_inspectTarget);
            return true;
        }
        if (committed && committed->crystal && (key == QLatin1String("repA") || key == QLatin1String("repB") || key == QLatin1String("repC"))) {
            std::array<int, 3> r = m_structurePending.rep.value_or(std::array<int, 3>{committed->crystal->rep[0], committed->crystal->rep[1], committed->crystal->rep[2]});
            int idx = key == QLatin1String("repA") ? 0 : key == QLatin1String("repB") ? 1 : 2;
            r[idx] = std::clamp(v.toInt(), 1, 64);
            m_structurePending.rep = r;
            m_pendingText = tr("Build %1\u00D7%2\u00D7%3 supercell").arg(r[0]).arg(r[1]).arg(r[2]);
            previewStructurePending(m_inspectTarget);
            return true;
        }
        Q_UNUSED(sd0);
        return mutateObject(m_inspectTarget, [&](SceneObject& o) {
            auto* sd = o.asMut<StructureData>();
            if (key == QLatin1String("rep")) sd->rep = representationFromKey(v.toString());
            else if (key == QLatin1String("colors")) sd->colors = colorSchemeFromKey(v.toString());
            else if (key == QLatin1String("atomScale")) sd->atomScale = std::clamp(v.toDouble(), 0.05, 1.2);
            else if (key == QLatin1String("bondRadius")) sd->bondRadius = std::clamp(v.toDouble(), 0.02, 0.6);
            else if (key == QLatin1String("showAtoms")) sd->showAtoms = v.toBool();
            else if (key == QLatin1String("showBonds")) sd->showBonds = v.toBool();
            else if (key == QLatin1String("showBoundaryImages")) sd->showBoundaryImages = v.toBool();
            else if (key == QLatin1String("uniformColor")) { if (!parseHex(v, sd->uniformColor)) return false; }
            else if (key == QLatin1String("roughness")) sd->roughness = std::clamp(v.toDouble(), 0.02, 1.0);
            else if (key == QLatin1String("metallic")) sd->metallic = std::clamp(v.toDouble(), 0.0, 1.0);
            else return false;
            m_pendingText = tr("Change %1 display").arg(o.name);
            return true;
        });
    }
    // ---------------------------------------------------------------- others
    return mutateObject(m_inspectTarget, [&](SceneObject& o) {
        if (auto* u = o.asMut<UnitCellData>()) {
            if (key == QLatin1String("cellI")) u->cell[0] = std::max(0, v.toInt());
            else if (key == QLatin1String("cellJ")) u->cell[1] = std::max(0, v.toInt());
            else if (key == QLatin1String("cellK")) u->cell[2] = std::max(0, v.toInt());
            else if (key == QLatin1String("color")) { if (!parseHex(v, u->color)) return false; }
            else if (key == QLatin1String("lineWidth")) u->lineWidth = std::clamp(v.toDouble(), 0.5, 6.0);
            else return false;
            if (const Structure* st = m_doc->structure(u->structure); st && st->crystal)
                for (int t = 0; t < 3; ++t) u->cell[t] = std::min(u->cell[t], st->crystal->rep[t] - 1);
            m_pendingText = tr("Edit unit cell");
            return true;
        }
        if (auto* a = o.asMut<AnnotationData>()) {
            if (key == QLatin1String("text")) a->text = v.toString();
            else if (key == QLatin1String("color")) { if (!parseHex(v, a->color)) return false; }
            else return false;
            m_pendingText = tr("Edit annotation");
            return true;
        }
        if (auto* n = o.asMut<NucleusData>()) {
            if (key == QLatin1String("a")) {
                int a = v.toInt();
                if (a < n->z || a > 300) { m_inspectorError = tr("Mass number must be at least Z."); return false; }
                n->a = a;
            } else if (key == QLatin1String("showComposition")) n->showComposition = v.toBool();
            else return false;
            m_pendingText = tr("Edit nucleus");
            return true;
        }
        if (auto* ax = o.asMut<AxesData>()) {
            if (key == QLatin1String("axesLength")) ax->length = std::max(0.0, v.toDouble());
            else if (key == QLatin1String("axesLabels")) ax->labels = v.toBool();
            else return false;
            m_pendingText = tr("Edit axes");
            return true;
        }
        return false;
    });
}

// ============================================================================ previews
void AppController::previewStructureEdit(ObjectId sid, std::shared_ptr<Structure> s) {
    SceneObjectPtr committedObj = m_doc->objectPtr(sid);
    if (!committedObj || !s) return;
    SceneObjectPtr cur = current(sid);
    auto c = std::make_shared<SceneObject>(*cur);
    c->asMut<StructureData>()->structure = std::move(s);
    setOverride(c);
    m_previewStructure = sid;
    if (auto* sd = committedObj->as<StructureData>()) m_previewReference = std::make_shared<StructureData>(*sd);
}

void AppController::previewTorsionPending() {
    const ObjectId measId = m_torsionPending.meas;
    SceneObjectPtr mo = current(measId);
    auto* md = mo ? mo->as<MeasurementData>() : nullptr;
    if (!md || md->refs.size() != 4) return;
    const ObjectId sid = md->refs[0].structure;
    const Structure* base = m_doc->structure(sid);
    if (!base) return;
    const AtomId a = md->refs[0].atom, b = md->refs[1].atom, c = md->refs[2].atom, d = md->refs[3].atom;
    std::shared_ptr<Structure> s = std::make_shared<Structure>(*base);
    bool changed = false;
    if (m_torsionPending.angle) {
        TorsionEdit e = setDihedral(*s, a, b, c, d, *m_torsionPending.angle);
        if (!e.ok) {
            m_inspectorError = e.error;
            m_pendingBlocked = true;
            m_torsionPending.angle.reset();
            return;
        }
        s = e.result;
        changed = true;
    }
    const AtomId pairs[3][2] = {{a, b}, {b, c}, {c, d}};
    for (int i = 0; i < 3; ++i) {
        if (!m_torsionPending.bond[i]) continue;
        TorsionEdit e = setBondLength(*s, pairs[i][0], pairs[i][1], *m_torsionPending.bond[i]);
        if (!e.ok) { m_inspectorError = e.error; m_pendingBlocked = true; return; }
        s = e.result;
        changed = true;
    }
    if (!changed) {
        m_overrides.erase(sid);
        m_previewStructure = kNoObject;
        m_previewReference.reset();
        m_torsionRef.reset();
        return;
    }
    previewStructureEdit(sid, s);
    const Atom* A[4] = {base->atom(a), base->atom(b), base->atom(c), base->atom(d)};
    if (A[0] && A[1] && A[2] && A[3]) {
        TorsionGizmo ref;
        ref.measurement = measId;
        MeasureResult r = measureDihedral(A[0]->pos, A[1]->pos, A[2]->pos, A[3]->pos);
        ref.original = r.ok ? r.value : 0;
        ref.originalD = A[3]->pos;
        m_torsionRef = ref;
    }
    // constraints touching this structure (other than the edited torsion itself)
    for (const ConstraintResidual& r : evaluateConstraints(*m_doc, sid, s.get())) {
        if (r.measurement == measId || r.satisfied) continue;
        m_inspectorError = tr("Constraint \u201C%1\u201D would be violated (target %2, would be %3). The last valid model is kept until this is resolved.")
                               .arg(r.name).arg(r.target, 0, 'f', 3).arg(r.value, 0, 'f', 3);
        m_pendingBlocked = true;
        break;
    }
}

void AppController::previewAtomPending() {
    ObjectId sid = kNoObject;
    std::vector<AtomId> ids;
    for (auto& [s, set] : m_sel.atoms)
        if (!set.empty()) { sid = s; ids.assign(set.begin(), set.end()); break; }
    const Structure* base = m_doc->structure(sid);
    if (!base) return;
    std::shared_ptr<Structure> s = std::make_shared<Structure>(*base);
    bool changed = false;
    if (m_atomPending.element) {
        const EditScope scope = m_atomPending.scope == QLatin1String("equivalent") ? EditScope::EquivalentSites : EditScope::ThisSiteOnly;
        if (base->crystal) {
            s = substituteSites(*s, ids, *m_atomPending.element, scope);
        } else {
            for (AtomId id : ids)
                if (Atom* a = s->atomMut(id)) a->z = *m_atomPending.element;
            s->finalize();
        }
        changed = true;
    }
    if (m_atomPending.pos && ids.size() == 1) {
        if (Atom* a = s->atomMut(ids.front())) {
            a->pos = *m_atomPending.pos;
            changed = true;
        }
        s->finalize();
    }
    if (!changed || !s) return;
    previewStructureEdit(sid, s);
    auto issues = forma::validateStructure(*s);
    for (const ChemIssue& i : issues)
        if (i.blocking) { m_inspectorError = i.text; break; }
}

void AppController::previewStructurePending(ObjectId sid) {
    const Structure* base = m_doc->structure(sid);
    if (!base || !base->crystal) return;
    std::shared_ptr<Structure> s;
    QString err;
    if (m_structurePending.rep) {
        auto r = *m_structurePending.rep;
        const CrystalInfo& c = *base->crystal;
        size_t bytes = estimateSupercellBytes(c, r[0], r[1], r[2]);
        if (bytes > (size_t(6) << 30)) {
            m_inspectorError = tr("A %1\u00D7%2\u00D7%3 supercell needs about %4 GB; that exceeds the 6 GB safety limit.")
                                   .arg(r[0]).arg(r[1]).arg(r[2]).arg(double(bytes) / (1 << 30), 0, 'f', 1);
            m_pendingBlocked = true;
            return;
        }
        s = replicate(*base, r[0], r[1], r[2], &err);
        if (!s) { m_inspectorError = err; m_pendingBlocked = true; return; }
    }
    if (m_structurePending.cell) {
        s = withCellParams(s ? *s : *base, *m_structurePending.cell, &err);
        if (!s) { m_inspectorError = err; m_pendingBlocked = true; return; }
    }
    if (s) previewStructureEdit(sid, s);
}

// ============================================================================ viewport drags
void AppController::onPlaneDrag(quint64 plane, double offset, int phase) {
    SceneObjectPtr o = current(plane);
    auto* p = o ? o->as<PlaneData>() : nullptr;
    if (!p) return;
    if (phase == 0) {
        if (!m_sel.hasObject(plane) || m_sel.primary != plane) {
            Selection s;
            s.objects.insert(plane);
            s.primary = plane;
            m_sel = s;
            selectionTouched();
        }
        m_planeDragStart = p->offset;
        return;
    }
    if (phase == 3) { revert(); return; }
    double off = m_planeDragStart + offset;
    if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier) {
        // snap to quarter interplanar spacings (atomic layers of the diamond / fcc stacking)
        SceneObjectPtr so = current(p->structure);
        auto* sd = so ? so->as<StructureData>() : nullptr;
        if (sd && sd->structure && sd->structure->crystal && p->useMiller) {
            double d = sd->structure->crystal->cell.dSpacing(p->hkl) / 4.0;
            if (d > 0) off = std::round(off / d) * d;
        }
    }
    m_pendingText = tr("Move section plane");
    mutateObject(plane, [&](SceneObject& ob) { ob.asMut<PlaneData>()->offset = off; return true; });
    scheduleSnapshot();
    refreshInspector();
    if (phase == 2) apply();   // releasing the handle commits one history entry
}

void AppController::onTorsionDrag(quint64 meas, double angle, int phase) {
    if (phase == 0) {
        if (m_sel.primary != meas) {
            Selection s;
            s.objects.insert(meas);
            s.primary = meas;
            m_sel = s;
            selectionTouched();
        }
        return;
    }
    if (phase == 3) { revert(); return; }
    m_inspectorError.clear();
    m_pendingBlocked = false;
    m_torsionPending.meas = meas;
    m_torsionPending.angle = wrapDegrees(angle);
    if (SceneObjectPtr o = current(meas)) m_pendingText = tr("Set %1 to %2\u00B0").arg(o->name).arg(*m_torsionPending.angle, 0, 'f', 1);
    previewTorsionPending();
    scheduleSnapshot();
    refreshInspector();
}

} // namespace forma
