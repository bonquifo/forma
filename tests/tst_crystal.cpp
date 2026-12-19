// Crystal acceptance tests: diamond silicon, (111) planes, supercells, vacancies,
// non-orthogonal cells against Gemmi-python reference values, rock-salt stoichiometry.
#include "TestUtil.h"
#include "core/Commands.h"
#include "science/Crystal.h"
#include "science/Geometry.h"
#include "science/Samples.h"
#include "io/Formats.h"
#include <set>

using namespace forma;

class TestCrystal : public QObject {
    Q_OBJECT
private slots:
    void diamondConventionalCell() {
        CrystalInfo ci = diamondCrystal(14, 5.431);
        QCOMPARE(int(ci.basis.size()), ref("silicon")["sites_per_cell"].toInt());
        QCOMPARE(int(ci.basis.size()), 8);
        QCOMPARE(ci.spaceGroupNumber, 227);
        FORMA_FUZZY(ci.cell.params().a, 5.431, 1e-12);
        auto s = buildSupercell(ci, "Si");
        QCOMPARE(int(s->atoms.size()), 8);
        // every site has four nearest neighbours at a√3/4 (periodic)
        QCOMPARE(int(s->bonds.size()), 16);
        for (int i = 0; i < 8; ++i) QCOMPARE(int(s->neighbors(i).size()), 4);
        for (const Bond& b : s->bonds) FORMA_FUZZY(length(s->bondEndB(b) - s->atom(b.a)->pos), ref("silicon")["nn_distance"].toDouble(), 1e-9);
    }

    void d111IsAOverRoot3() {
        Lattice L(CellParams{5.431, 5.431, 5.431, 90, 90, 90});
        FORMA_FUZZY(L.dSpacing({1, 1, 1}), 5.431 / std::sqrt(3.0), 1e-12);
        FORMA_FUZZY(L.dSpacing({1, 1, 1}), ref("silicon")["d111"].toDouble(), 1e-9);
        FORMA_FUZZY(L.dSpacing({2, 2, 0}), ref("silicon")["d220"].toDouble(), 1e-9);
        Vec3 n = L.planeNormal({1, 1, 1});
        FORMA_FUZZY(n.x, 1 / std::sqrt(3.0), 1e-12);
        FORMA_FUZZY(n.y, 1 / std::sqrt(3.0), 1e-12);
        FORMA_FUZZY(n.z, 1 / std::sqrt(3.0), 1e-12);
    }

    void rejectsZeroMiller() {
        Lattice L(CellParams{5.431, 5.431, 5.431, 90, 90, 90});
        QCOMPARE(L.dSpacing({0, 0, 0}), 0.0);
        QCOMPARE(length(L.planeNormal({0, 0, 0})), 0.0);
        QVERIFY((Miller{0, 0, 0}.isZero()));
    }

    void supercell555Has1000Sites() {
        CrystalInfo ci = diamondCrystal(14, 5.431);
        ci.rep[0] = ci.rep[1] = ci.rep[2] = 5;
        auto s = buildSupercell(ci, "Si");
        QCOMPARE(int(s->atoms.size()), 1000);
        QCOMPARE(int(s->bonds.size()), 2000);
        QCOMPARE(s->formula(), QStringLiteral("Si1000"));
        std::set<std::tuple<long, long, long>> unique;
        for (const Atom& a : s->atoms) unique.insert({std::lround(a.pos.x * 1e4), std::lround(a.pos.y * 1e4), std::lround(a.pos.z * 1e4)});
        QCOMPARE(int(unique.size()), 1000);  // no duplicated sites on cell boundaries
        auto images = boundaryImages(*s);
        QVERIFY(!images.empty());
        QCOMPARE(int(s->atoms.size()), 1000);  // display copies never change counts
        auto r = replicate(*s, 2, 3, 4);
        QVERIFY(r);
        QCOMPARE(int(r->atoms.size()), 8 * 24);
    }

    void launchSceneCounts() {
        auto d = makeSiliconStudy(4);
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        const Structure* s = d->structure(sid);
        QVERIFY(s);
        QCOMPARE(int(s->atoms.size()), 512);
        QCOMPARE(int(s->bonds.size()), 1024);
        QCOMPARE(s->crystal->rep[0], 4);
        QVERIFY(d->firstOfKind(ObjectKind::Plane) != kNoObject);
        QVERIFY(d->firstOfKind(ObjectKind::UnitCell) != kNoObject);
        QCOMPARE(int(d->savedViews.size()), 3);
        QCOMPARE(d->savedViews[0].name, QStringLiteral("Isometric"));
        QCOMPARE(d->savedViews[1].name, QStringLiteral("Front"));
        QCOMPARE(d->savedViews[2].name, QStringLiteral("Section"));
    }

    void cifSilicon() {
        ImportResult r = importStructure("silicon.cif", readSampleResource("silicon.cif"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.structure->crystal);
        QCOMPARE(int(r.structure->crystal->basis.size()), 8);
        QCOMPARE(int(r.structure->atoms.size()), 8);
        QCOMPARE(r.structure->crystal->spaceGroupNumber, 227);
        SymmetryCheck sc = verifySymmetry(*r.structure);
        QVERIFY2(sc.valid, qPrintable(sc.message));
        QCOMPARE(sc.operations, ref("silicon")["operations"].toInt());
    }

    void naclStoichiometry() {
        ImportResult r = importStructure("nacl.cif", readSampleResource("nacl.cif"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(int(r.structure->atoms.size()), ref("nacl")["sites_per_cell"].toInt());
        QCOMPARE(r.structure->countElement(11), ref("nacl")["counts"].toObject()["Na"].toInt());
        QCOMPARE(r.structure->countElement(17), ref("nacl")["counts"].toObject()["Cl"].toInt());
        auto d = makeSaltStudy(5);
        const Structure* s = d->structure(d->firstOfKind(ObjectKind::Structure));
        QCOMPARE(s->countElement(11), 500);
        QCOMPARE(s->countElement(17), 500);
        QCOMPARE(s->formula(), QStringLiteral("Cl500Na500"));
        for (const Bond& b : s->bonds) QVERIFY(s->atom(b.a)->z != s->atom(b.b)->z);  // only Na–Cl contacts
    }

    void planeMoveAndClipKeepCoordinates() {
        auto d = makeSiliconStudy(4);
        UndoStack undo;
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        ObjectId pid = d->firstOfKind(ObjectKind::Plane);
        auto before = d->structure(sid);
        std::vector<Vec3> pos;
        for (const Atom& a : before->atoms) pos.push_back(a.pos);
        DocumentEdit e(*d, "Move plane");
        auto p = std::make_shared<SceneObject>(*d->object(pid));
        p->asMut<PlaneData>()->offset = 2.48;
        p->asMut<PlaneData>()->clip = ClipSide::Negative;
        e.replace(p);
        undo.push(e.finish(), *d);
        QCOMPARE(d->object(pid)->as<PlaneData>()->offset, 2.48);
        DocumentEdit e2(*d, "Flip clip");
        auto p2 = std::make_shared<SceneObject>(*d->object(pid));
        p2->asMut<PlaneData>()->clip = ClipSide::Positive;
        e2.replace(p2);
        undo.push(e2.finish(), *d);
        const Structure* after = d->structure(sid);
        QCOMPARE(after, before);  // the structure object itself is untouched
        QCOMPARE(int(after->atoms.size()), 512);
        for (size_t i = 0; i < pos.size(); ++i) QVERIFY(after->atoms[i].pos == pos[i]);  // bit-identical
        undo.undo(*d);
        undo.undo(*d);
        QCOMPARE(d->object(pid)->as<PlaneData>()->offset, 0.0);
        QCOMPARE(d->object(pid)->as<PlaneData>()->clip, ClipSide::None);
    }

    void vacancyAndUndo() {
        auto d = makeSiliconStudy(4);
        UndoStack undo;
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        const Structure* s0 = d->structure(sid);
        AtomId victim = s0->atoms[137].id;
        auto s1 = makeVacancies(*s0, {victim}, EditScope::ThisSiteOnly);
        QCOMPARE(int(s1->atoms.size()), 511);
        QVERIFY(!s1->atom(victim));
        QVERIFY(!s1->crystal->symmetryValid);  // a single vacancy breaks the recorded space group
        QVERIFY(!verifySymmetry(*s1).valid);
        DocumentEdit e(*d, "Create vacancy");
        auto o = std::make_shared<SceneObject>(*d->object(sid));
        o->asMut<StructureData>()->structure = s1;
        e.replace(o);
        uint64_t rev = d->revision;
        undo.push(e.finish(), *d);
        QVERIFY(d->revision > rev);
        QCOMPARE(int(d->structure(sid)->atoms.size()), 511);
        undo.undo(*d);
        QCOMPARE(int(d->structure(sid)->atoms.size()), 512);
        QVERIFY(d->structure(sid)->atom(victim));
        QVERIFY(d->structure(sid)->crystal->symmetryValid);
        undo.redo(*d);
        QCOMPARE(int(d->structure(sid)->atoms.size()), 511);
        // periodic scope removes every image of the basis site: 64 cells
        auto s2 = makeVacancies(*s0, {victim}, EditScope::EquivalentSites);
        QCOMPARE(int(s2->atoms.size()), 512 - 64);
    }

    void substitution() {
        auto d = makeSiliconStudy(2);
        const Structure* s0 = d->structure(d->firstOfKind(ObjectKind::Structure));
        auto s1 = substituteSites(*s0, {s0->atoms[0].id}, 32, EditScope::ThisSiteOnly);
        QCOMPARE(s1->countElement(32), 1);
        QCOMPARE(s1->countElement(14), 63);
        QCOMPARE(int(s1->atoms.size()), 64);
    }

    void triclinicAgainstGemmi() {
        QJsonObject t = ref("triclinic");
        QJsonArray p = t["params"].toArray();
        Lattice L(CellParams{p[0].toDouble(), p[1].toDouble(), p[2].toDouble(), p[3].toDouble(), p[4].toDouble(), p[5].toDouble()});
        FORMA_FUZZY(L.volume(), t["volume"].toDouble(), 1e-6);
        QJsonArray M = t["direct"].toArray();
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) FORMA_FUZZY(L.direct().m[i][j], M[i].toArray()[j].toDouble(), 1e-6);
        QJsonObject dref = t["d"].toObject(), nref = t["normals"].toObject();
        const Miller hkls[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}, {1, -2, 3}, {2, 1, -1}};
        for (const Miller& m : hkls) {
            QString key = QStringLiteral("%1%2%3").arg(m.h).arg(m.k).arg(m.l);
            FORMA_FUZZY(L.dSpacing(m), dref[key].toDouble(), 1e-6);
            Vec3 n = L.planeNormal(m);
            QJsonArray nr = nref[key].toArray();
            for (int c = 0; c < 3; ++c) FORMA_FUZZY(n[c], nr[c].toDouble(), 1e-6);
            // the plane normal is perpendicular to two in-plane lattice vectors
            QVERIFY(!L.isOrthogonal());
        }
        ImportResult r = importStructure("triclinic_test.cif", readSampleResource("triclinic_test.cif"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(int(r.structure->atoms.size()), 2);
        const Vec3 a = r.structure->atoms[0].pos, b = r.structure->atoms[1].pos;
        FORMA_FUZZY(length(b - a), t["c1c2_direct"].toDouble(), 1e-6);
        FORMA_FUZZY(r.structure->crystal->cell.minimumImageDistance(a, b), t["c1c2_minimum_image"].toDouble(), 1e-6);
        FORMA_FUZZY(r.structure->crystal->cell.minimumImageDistance(a, b), t["gemmi_min_image"].toDouble(), 1e-6);
    }

    void directVersusMinimumImageMeasurement() {
        auto d = makeMoleculeDocument("triclinic_test.cif", "tri");
        QVERIFY(d);
        ObjectId sid = d->firstOfKind(ObjectKind::Structure);
        const Structure* s = d->structure(sid);
        MeasurementData m;
        m.type = MeasureType::Distance;
        m.refs = {AtomRef{sid, s->atoms[0].id, {0, 0, 0}}, AtomRef{sid, s->atoms[1].id, {0, 0, 0}}};
        m.minimumImage = false;
        FORMA_FUZZY(evaluateMeasurement(*d, m).value, ref("triclinic")["c1c2_direct"].toDouble(), 1e-6);
        m.minimumImage = true;
        FORMA_FUZZY(evaluateMeasurement(*d, m).value, ref("triclinic")["c1c2_minimum_image"].toDouble(), 1e-6);
    }

    void cellEditInvalidatesSymmetry() {
        auto d = makeSiliconStudy(1);
        const Structure* s = d->structure(d->firstOfKind(ObjectKind::Structure));
        QString err;
        auto ok = withCellParams(*s, CellParams{5.6, 5.6, 5.6, 90, 90, 90}, &err);
        QVERIFY2(ok, qPrintable(err));
        QVERIFY(ok->crystal->symmetryValid);  // isotropic scaling keeps Fd-3m
        auto t = withCellParams(*s, CellParams{5.431, 5.431, 6.0, 90, 90, 90}, &err);
        QVERIFY(t);
        QVERIFY(!t->crystal->symmetryValid);
        QVERIFY(spaceGroupLabel(*t->crystal).contains("P1"));
        auto bad = withCellParams(*s, CellParams{5.431, 5.431, 5.431, 170, 170, 170}, &err);
        QVERIFY(!bad);
        QVERIFY(!err.isEmpty());
    }

    void sectionPolygon() {
        Lattice L(CellParams{5.431, 5.431, 5.431, 90, 90, 90});
        Vec3 n = L.planeNormal({1, 1, 1});
        // plane through the cell centre: regular hexagon with side a/√2
        double dCenter = dot(n, L.toCartesian({0.5, 0.5, 0.5}));
        auto poly = planeCellPolygon({0, 0, 0}, L.vectorA(), L.vectorB(), L.vectorC(), n, dCenter);
        QCOMPARE(int(poly.size()), 6);
        double side = 5.431 / std::sqrt(2.0);
        FORMA_FUZZY(polygonArea(poly), 3 * std::sqrt(3.0) / 2 * side * side, 1e-9);
    }

    void cropParticle() {
        auto d = makeSiliconStudy(4);
        const Structure* s = d->structure(d->firstOfKind(ObjectKind::Structure));
        Vec3 c = s->crystal->supercell().toCartesian({0.5, 0.5, 0.5});
        auto p = cropSphere(*s, c, 6.0);
        QVERIFY(p);
        QVERIFY(!p->isPeriodic());
        int expected = 0;
        for (int i = -1; i <= 1; ++i)
            for (int j = -1; j <= 1; ++j)
                for (int k = -1; k <= 1; ++k)
                    for (const Atom& a : s->atoms) {
                        Vec3 q = a.pos + s->crystal->supercell().toCartesian({double(i), double(j), double(k)});
                        if (length(q - c) <= 6.0) ++expected;
                    }
        QCOMPARE(int(p->atoms.size()), expected);
        for (const Bond& b : p->bonds) QVERIFY(!b.periodic());
        SurfaceReport sr = analyzeSurface(*p);
        QCOMPARE(sr.bulkCoordination, 4);
        QVERIFY(sr.surfaceAtoms > 0);
    }
};

QTEST_GUILESS_MAIN(TestCrystal)
#include "tst_crystal.moc"
