// Chemistry acceptance tests: ethanol, measurements, conformer torsion editing,
// ring blocking, constraints, validation and RDKit-backed services.
#include "TestUtil.h"
#include "core/Commands.h"
#include "io/Formats.h"
#include "io/ProjectFile.h"
#include "science/ChemRDKit.h"
#include "science/Chemistry.h"
#include "science/Constraints.h"
#include "science/Geometry.h"
#include "science/Samples.h"

using namespace forma;

namespace {
std::shared_ptr<Structure> load(const char* name) {
    ImportResult r = importStructure(QString::fromLatin1(name), readSampleResource(QString::fromLatin1(name)));
    if (!r.ok()) qFatal("load %s: %s", name, qPrintable(r.error));
    return r.structure;
}
std::vector<double> bondLengths(const Structure& s) {
    std::vector<double> out;
    for (const Bond& b : s.bonds) out.push_back(length(s.atom(b.b)->pos - s.atom(b.a)->pos));
    return out;
}
} // namespace

class TestChemistry : public QObject {
    Q_OBJECT
private slots:
    void ethanolFromSdf() {
        auto s = load("ethanol.sdf");
        QJsonObject e = ref("ethanol");
        QCOMPARE(s->formula(), e["formula"].toString());
        QCOMPARE(int(s->atoms.size()), 9);
        QCOMPARE(int(s->bonds.size()), 8);
        FORMA_FUZZY(s->molecularMass(), e["mass"].toDouble(), 0.01);
        FORMA_FUZZY(measureDistance(s->atoms[0].pos, s->atoms[1].pos).value, e["d_c0_c1"].toDouble(), 1e-6);
        FORMA_FUZZY(measureDistance(s->atoms[1].pos, s->atoms[2].pos).value, e["d_c1_o2"].toDouble(), 1e-6);
        FORMA_FUZZY(measureAngle(s->atoms[0].pos, s->atoms[1].pos, s->atoms[2].pos).value, e["angle_c0_c1_o2"].toDouble(), 1e-6);
        for (const char* key : {"dihedral_h_c0_c1_o2", "dihedral_c0_c1_o2_h"}) {
            QJsonObject dj = e[QLatin1String(key)].toObject();
            QJsonArray ix = dj["atoms"].toArray();
            MeasureResult r = measureDihedral(s->atoms[ix[0].toInt()].pos, s->atoms[ix[1].toInt()].pos, s->atoms[ix[2].toInt()].pos,
                                              s->atoms[ix[3].toInt()].pos);
            QVERIFY(r.ok);
            FORMA_FUZZY(r.value, dj["value"].toDouble(), 1e-6);  // signed, IUPAC convention, matches RDKit
        }
        for (const Bond& b : s->bonds) QVERIFY(!b.inferred);
    }

    void ethanolFromXyzInfersBonds() {
        auto s = load("ethanol.xyz");
        QCOMPARE(int(s->atoms.size()), 9);
        QCOMPARE(int(s->bonds.size()), 8);
        QVERIFY(s->connectivityInferred);
        for (const Bond& b : s->bonds) QVERIFY(b.inferred);
        QCOMPARE(s->formula(), QStringLiteral("C2H6O"));
    }

    void degenerateMeasurements() {
        QVERIFY(!measureAngle({0, 0, 0}, {0, 0, 0}, {1, 0, 0}).ok);
        MeasureResult r = measureDihedral({0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 1, 0});
        QVERIFY(!r.ok);
        QVERIFY(!r.error.isEmpty());
        FORMA_FUZZY(measureDihedral({1, 1, 0}, {0, 0, 0}, {0, 0, 1}, {1, -1, 1}).value, -90.0, 1e-9);
        FORMA_FUZZY(measureDihedral({1, 1, 0}, {0, 0, 0}, {0, 0, 1}, {-1, 1, 1}).value, 90.0, 1e-9);
    }

    void conformerScene() {
        QString err;
        auto d = makeConformerStudy(&err);
        QVERIFY2(d, qPrintable(err));
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        const Structure* s = d->structure(sid);
        QCOMPARE(int(s->atoms.size()), ref("conformer")["atoms"].toInt());
        QCOMPARE(int(s->bonds.size()), ref("conformer")["bonds"].toInt());
        QCOMPARE(s->formula(), ref("conformer")["formula"].toString());
        ObjectId tid = d->firstOfKind(ObjectKind::Measurement);
        const MeasurementData* m = d->object(tid)->as<MeasurementData>();
        QVERIFY(m->torsionEditor);
        QCOMPARE(int(m->refs.size()), 4);
        // the torsion is about the biaryl single bond: C(phenyl)–C(pyridyl), pyridyl N as 4th atom
        QCOMPARE(s->atom(m->refs[1].atom)->z, 6);
        QCOMPARE(s->atom(m->refs[2].atom)->z, 6);
        QCOMPARE(s->atom(m->refs[3].atom)->z, 7);
        QVERIFY(!bondInRing(*s, m->refs[1].atom, m->refs[2].atom));
        QCOMPARE(int(d->savedViews.size()), 3);
        QCOMPARE(int(d->revisions.size()), 2);
    }

    void torsionTo38_2() {
        auto d = makeConformerStudy();
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        const Structure* s = d->structure(sid);
        const MeasurementData* m = d->object(d->firstOfKind(ObjectKind::Measurement))->as<MeasurementData>();
        AtomId t[4] = {m->refs[0].atom, m->refs[1].atom, m->refs[2].atom, m->refs[3].atom};
        auto lengths0 = bondLengths(*s);
        TorsionEdit e = setDihedral(*s, t[0], t[1], t[2], t[3], 38.2);
        QVERIFY2(e.ok, qPrintable(e.error));
        MeasureResult after = measureDihedral(e.result->atom(t[0])->pos, e.result->atom(t[1])->pos, e.result->atom(t[2])->pos, e.result->atom(t[3])->pos);
        QVERIFY(std::abs(after.value - 38.2) < 0.1);
        FORMA_FUZZY(after.value, 38.2, 1e-9);
        auto lengths1 = bondLengths(*e.result);
        for (size_t i = 0; i < lengths0.size(); ++i) FORMA_FUZZY(lengths1[i], lengths0[i], 1e-9);  // locked lengths
        QCOMPARE(int(e.result->atoms.size()), int(s->atoms.size()));
        // atoms on the fixed side do not move
        TorsionSide side = torsionMovingSide(*s, t[1], t[2]);
        QVERIFY(side.ok);
        std::vector<bool> moving(s->atoms.size(), false);
        for (int i : side.moving) moving[i] = true;
        for (size_t i = 0; i < s->atoms.size(); ++i)
            if (!moving[i]) QVERIFY(e.result->atoms[i].pos == s->atoms[i].pos);
    }

    void torsionApplyRevertUndoRedoSaveReopen() {
        auto d = makeConformerStudy();
        UndoStack undo;
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        const MeasurementData m = *d->object(d->firstOfKind(ObjectKind::Measurement))->as<MeasurementData>();
        auto value = [&](const Document& doc) { return evaluateMeasurement(doc, m).value; };
        double original = value(*d);
        // preview (not committed) -> revert leaves the document untouched
        TorsionEdit preview = setDihedral(*d->structure(sid), m.refs[0].atom, m.refs[1].atom, m.refs[2].atom, m.refs[3].atom, 38.2);
        QVERIFY(preview.ok);
        QCOMPARE(undo.count(), 0);
        FORMA_FUZZY(value(*d), original, 1e-12);
        // apply = exactly one history entry
        DocumentEdit e(*d, "Set torsion 38.2\u00B0");
        auto o = std::make_shared<SceneObject>(*d->object(sid));
        o->asMut<StructureData>()->structure = preview.result;
        e.replace(o);
        undo.push(e.finish(), *d);
        QCOMPARE(undo.count(), 1);
        FORMA_FUZZY(value(*d), 38.2, 1e-9);
        undo.undo(*d);
        FORMA_FUZZY(value(*d), original, 1e-12);
        undo.redo(*d);
        FORMA_FUZZY(value(*d), 38.2, 1e-9);
        QString err;
        QByteArray bytes = saveProjectBytes(*d, &err);
        QVERIFY2(!bytes.isEmpty(), qPrintable(err));
        ProjectLoadResult r = loadProjectBytes(bytes);
        QVERIFY2(r.doc, qPrintable(r.error));
        FORMA_FUZZY(value(*r.doc), 38.2, 1e-9);
        const Structure* s2 = r.doc->structure(sid);
        const Structure* s1 = d->structure(sid);
        QCOMPARE(int(s2->atoms.size()), int(s1->atoms.size()));
        for (size_t i = 0; i < s1->atoms.size(); ++i) {
            QCOMPARE(s2->atoms[i].id, s1->atoms[i].id);  // stable IDs survive save/load
            QVERIFY(s2->atoms[i].pos == s1->atoms[i].pos);  // lossless coordinates
        }
    }

    void ringTorsionBlocked() {
        auto s = load("cyclohexane.sdf");
        auto rings = findRings(*s);
        QCOMPARE(int(rings.size()), 1);
        QCOMPARE(int(rings[0].size()), 6);
        int a = rings[0][0], b = rings[0][1];
        int ia = -1, id = -1;
        for (int n : s->neighbors(a)) if (n != b && s->atoms[n].z == 6) ia = n;
        for (int n : s->neighbors(b)) if (n != a && s->atoms[n].z == 6) id = n;
        TorsionEdit e = setDihedral(*s, s->atoms[ia].id, s->atoms[a].id, s->atoms[b].id, s->atoms[id].id, 10.0);
        QVERIFY(!e.ok);
        QVERIFY(e.error.contains("ring"));
        QVERIFY(!e.result);
    }

    void constraintsSolveAndConflict() {
        auto d = makeMoleculeDocument("ethanol.sdf", "Ethanol");
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        const Structure* s = d->structure(sid);
        auto addConstraint = [&](AtomId a, AtomId b, double target, const QString& name) {
            auto o = std::make_shared<SceneObject>();
            o->id = d->allocateId();
            o->parent = sid;
            o->name = name;
            o->kind = ObjectKind::Measurement;
            MeasurementData m;
            m.type = MeasureType::Distance;
            m.refs = {AtomRef{sid, a, {0, 0, 0}}, AtomRef{sid, b, {0, 0, 0}}};
            m.constraint = true;
            m.target = target;
            m.tolerance = 1e-3;
            o->data = m;
            d->putObject(o);
            return o->id;
        };
        AtomId c0 = s->atoms[0].id, c1 = s->atoms[1].id;
        addConstraint(c0, c1, 1.60, "C–C 1.60");
        ConstraintSolve ok = solveConstraints(*d, sid, *s, {});
        QVERIFY2(ok.ok, qPrintable(ok.message));
        FORMA_FUZZY(length(ok.result->atom(c0)->pos - ok.result->atom(c1)->pos), 1.60, 1e-3);
        addConstraint(c0, c1, 1.30, "C–C 1.30");  // contradicts the first
        ConstraintSolve bad = solveConstraints(*d, sid, *s, {});
        QVERIFY(!bad.ok);
        QVERIFY(!bad.result);  // the last valid model is kept by the caller
        QVERIFY(bad.message.contains("conflict"));
        bool anyResidual = false;
        for (const auto& r : bad.residuals) anyResidual |= !r.satisfied;
        QVERIFY(anyResidual);
    }

    void validation() {
        auto s = std::make_shared<Structure>(*load("ethanol.sdf"));
        QVERIFY(validateValence(*s).empty());
        QVERIFY(findClashes(*s).empty());
        // place a hydrogen on top of the oxygen: clash/coincidence flagged
        s->atoms[8].pos = s->atoms[2].pos + Vec3{0.05, 0, 0};
        s->finalize();
        auto issues = findClashes(*s);
        QVERIFY(!issues.empty());
        // five bonds on carbon: valence issue
        auto v = std::make_shared<Structure>(*load("ethanol.sdf"));
        Atom h;
        h.z = 1;
        h.pos = v->atoms[0].pos + Vec3{0, 0, 1.1};
        AtomId hid = v->addAtom(h);
        v->addBond(v->atoms[0].id, hid);
        v->finalize();
        auto vi = validateValence(*v);
        QVERIFY(!vi.empty());
        QCOMPARE(vi[0].kind, ChemIssue::Valence);
    }

    void hydrogensRemoveAndAdd() {
        auto s = load("ethanol.sdf");
        int removed = 0, added = 0;
        auto heavy = removeHydrogens(*s, {}, &removed);
        QCOMPARE(removed, 6);
        QCOMPARE(int(heavy->atoms.size()), 3);
        auto back = addHydrogensGeometric(*heavy, {}, &added);
        QCOMPARE(added, 6);
        QCOMPARE(back->formula(), QStringLiteral("C2H6O"));
        QVERIFY(validateValence(*back).empty());
        for (const Bond& b : back->bonds) {
            const Atom* a0 = back->atom(b.a);
            const Atom* a1 = back->atom(b.b);
            if (a0->z == 1 || a1->z == 1) {
                double L = length(a1->pos - a0->pos);
                QVERIFY(L > 0.9 && L < 1.15);
            }
        }
    }

    void rdkitServices() {
        if (!rdkitAvailable()) QSKIP("Built without RDKit");
        SmilesBuild b = buildFromSmiles("CCO");
        QVERIFY2(b.structure, qPrintable(b.error));
        QCOMPARE(b.structure->formula(), QStringLiteral("C2H6O"));
        QCOMPARE(int(b.structure->atoms.size()), 9);
        QCOMPARE(int(b.structure->bonds.size()), 8);
        // reproducible embedding (fixed seed)
        SmilesBuild b2 = buildFromSmiles("CCO");
        for (size_t i = 0; i < b.structure->atoms.size(); ++i) FORMA_FUZZY(length(b.structure->atoms[i].pos - b2.structure->atoms[i].pos), 0.0, 1e-9);
        QVERIFY(!buildFromSmiles("C1CC").structure);  // unclosed ring
        SanitizeReport sr = sanitizeCheck(*load("alanine.sdf"));
        QVERIFY(sr.ok);
        QCOMPARE(sr.stereocenters, 1);
        QCOMPARE(int(sr.cip.size()), 1);
        QCOMPARE(sr.cip[0].second, QStringLiteral("S"));  // L-alanine
    }

    void rdkitRelax() {
        if (!rdkitAvailable()) QSKIP("Built without RDKit");
        auto s = std::make_shared<Structure>(*load("ethanol.sdf"));
        s->atoms[0].pos += Vec3{0.25, -0.1, 0.15};  // strain the C–C bond
        s->finalize();
        RelaxOptions opt;
        opt.frozen = {s->atoms[2].id};
        std::atomic<bool> cancel{false};
        RelaxResult r = relaxStructure(*s, opt, &cancel);
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(r.converged);
        QCOMPARE(r.method, QStringLiteral("MMFF94"));
        QVERIFY(r.energyAfter < r.energyBefore);
        QVERIFY(r.result->atom(s->atoms[2].id)->pos == s->atoms[2].pos);  // frozen atom untouched
        FORMA_FUZZY(length(r.result->atoms[0].pos - r.result->atoms[1].pos), ref("ethanol")["d_c0_c1"].toDouble(), 0.02);
        cancel = true;
        RelaxResult c = relaxStructure(*s, opt, &cancel);
        QVERIFY(c.cancelled);
        QVERIFY(!c.result);
        // a structure without force-field parameters explains why
        auto w = std::make_shared<Structure>();
        Atom u;
        u.z = 92;
        w->addAtom(u);
        u.pos = {2.5, 0, 0};
        u.z = 1;
        w->addAtom(u);
        w->addBond(1, 2);
        w->finalize();
        RelaxResult m = relaxStructure(*w, opt);
        QVERIFY(!m.ok);
        QVERIFY(!m.error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestChemistry)
#include "tst_chemistry.moc"
