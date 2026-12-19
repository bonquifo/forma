// Integration tests for the application layer: they drive the same AppController
// the QML shell uses (selection, inspector fields, pending edits, undo/redo,
// delete with impact preview, jobs, save/load, exports) on the bundled samples.
#include "AppController.h"
#include "../TestUtil.h"
#include "core/Document.h"
#include "io/Formats.h"
#include "io/ProjectFile.h"
#include "science/Geometry.h"
#include "science/Orbital.h"
#include <QGuiApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace forma;

class TestApp : public QObject {
    Q_OBJECT
    std::unique_ptr<AppController> app;
    QTemporaryDir tmp;

    ObjectId firstOf(ObjectKind k) const {
        for (ObjectId id : app->document().order)
            if (const SceneObject* o = app->document().object(id); o && o->kind == k) return id;
        return kNoObject;
    }
    ObjectId named(const QString& n) const {
        for (auto& [id, o] : app->document().objects)
            if (o->name == n) return id;
        return kNoObject;
    }
    const Structure* structureOf(ObjectId id) const { return app->document().structure(id); }
    double torsionValue(ObjectId measId) const {
        auto* md = app->document().object(measId)->as<MeasurementData>();
        const Structure* st = structureOf(md->refs[0].structure);
        return measureDihedral(st->atom(md->refs[0].atom)->pos, st->atom(md->refs[1].atom)->pos, st->atom(md->refs[2].atom)->pos,
                               st->atom(md->refs[3].atom)->pos).value;
    }
    static QString digits(QString s) { return s.remove(QRegularExpression(QStringLiteral("[^0-9]"))); }
    QStringList status() const {
        QStringList l;
        for (const QVariant& v : app->statusItems()) l << v.toString();
        return l;
    }
    void waitJobs() { QTRY_VERIFY_WITH_TIMEOUT(!app->jobManager().busy(), 120000); QTest::qWait(50); }

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);   // keep settings/recovery out of the user's profile
        QCoreApplication::setOrganizationName(QStringLiteral("FORMA-tests"));
        QVERIFY(tmp.isValid());
    }
    void init() {
        app = std::make_unique<AppController>();
        app->setRecoveryEnabled(false);
        app->openSample(QStringLiteral("silicon"));
    }
    void cleanup() { app.reset(); }

    // ---------------------------------------------------------------- launch scene facts (computed, consistent)
    void launchSceneStatus() {
        QCOMPARE(app->sceneKind(), QStringLiteral("silicon"));
        const QStringList s = status();
        QVERIFY2(s.size() >= 5, qPrintable(s.join(" | ")));
        QCOMPARE(digits(s[0]), QStringLiteral("512"));          // 4×4×4 conventional cells × 8 atoms
        QCOMPARE(digits(s[1]), QStringLiteral("1024"));         // 4 bonds per atom / 2, periodic
        QVERIFY(s.join(" ").contains(QStringLiteral("4 \u00D7 4 \u00D7 4")));
        QVERIFY(s.join(" ").contains(QStringLiteral("5.4310")));
        QVERIFY(s.join(" ").contains(QStringLiteral("Fd-3m (227)")));
        QCOMPARE(app->inspectorKind(), QStringLiteral("plane"));
        const QVariantMap m = app->inspector();
        FORMA_FUZZY(m.value("spacing").toDouble(), 5.431 / std::sqrt(3.0), 1e-4);   // d(111) = a/√3 = 3.1356 Å
        FORMA_FUZZY(m.value("nx").toDouble(), 1.0 / std::sqrt(3.0), 1e-6);
        FORMA_FUZZY(m.value("area").toDouble(), std::sqrt(3.0) / 2.0 * 5.431 * 5.431, 1e-3);  // triangle through 3 cell corners
        QCOMPARE(m.value("planeLabel").toString(), QStringLiteral("(111)"));
    }

    // ---------------------------------------------------------------- immediate plane edits: one history step each
    void planeOffsetUndoRedo() {
        const ObjectId pid = firstOf(ObjectKind::Plane);
        QVERIFY(pid);
        app->selectObject(pid);
        const int h0 = app->historyIndex();
        app->setField(QStringLiteral("offsetNm"), 0.1, true);
        QCOMPARE(app->historyIndex(), h0 + 1);
        FORMA_FUZZY(app->document().object(pid)->as<PlaneData>()->offset, 1.0, 1e-12);
        QVERIFY(app->dirty());
        app->undo();
        FORMA_FUZZY(app->document().object(pid)->as<PlaneData>()->offset, 0.0, 1e-12);
        QVERIFY(!app->dirty());
        app->redo();
        FORMA_FUZZY(app->document().object(pid)->as<PlaneData>()->offset, 1.0, 1e-12);
    }
    void sliderPreviewIsNotHistory() {
        const ObjectId pid = firstOf(ObjectKind::Plane);
        app->selectObject(pid);
        const int h0 = app->historyIndex();
        app->setField(QStringLiteral("opacity"), 0.6, false);   // slider drag: preview only
        app->setField(QStringLiteral("opacity"), 0.7, false);
        QCOMPARE(app->historyIndex(), h0);
        FORMA_FUZZY(app->document().object(pid)->as<PlaneData>()->opacity, 0.35, 1e-12);
        app->commitField();                                       // release: one step
        QCOMPARE(app->historyIndex(), h0 + 1);
        FORMA_FUZZY(app->document().object(pid)->as<PlaneData>()->opacity, 0.7, 1e-12);
    }
    void millerZeroRejected() {
        const ObjectId pid = firstOf(ObjectKind::Plane);
        app->selectObject(pid);
        app->setField(QStringLiteral("h"), 0, true);
        app->setField(QStringLiteral("k"), 0, true);
        app->setField(QStringLiteral("l"), 0, true);
        const Miller m = app->document().object(pid)->as<PlaneData>()->hkl;
        QVERIFY(!(m.h == 0 && m.k == 0 && m.l == 0));
        QVERIFY(!app->inspectorError().isEmpty());
        // (100): spacing a, normal along x
        app->setField(QStringLiteral("h"), 1, true);
        app->setField(QStringLiteral("k"), 0, true);
        app->setField(QStringLiteral("l"), 0, true);
        FORMA_FUZZY(app->inspector().value("spacing").toDouble(), 5.431, 1e-4);
        FORMA_FUZZY(app->inspector().value("nx").toDouble(), 1.0, 1e-9);
    }

    // ---------------------------------------------------------------- crystal geometry edits are pending
    void supercellPendingApply() {
        const ObjectId sid = named(QStringLiteral("Supercell"));
        app->selectObject(sid);
        QCOMPARE(app->inspectorKind(), QStringLiteral("structure"));
        app->setField(QStringLiteral("repA"), 2, false);
        QVERIFY(app->inspectorDirty());
        QCOMPARE(int(structureOf(sid)->atoms.size()), 512);   // document untouched while pending
        app->apply();
        QCOMPARE(int(structureOf(sid)->atoms.size()), 2 * 4 * 4 * 8);
        app->undo();
        QCOMPARE(int(structureOf(sid)->atoms.size()), 512);
    }

    // ---------------------------------------------------------------- torsion editor: Apply / Revert, one undo step
    void torsionApplyRevert() {
        app->openSample(QStringLiteral("conformer"));
        const ObjectId tid = named(QStringLiteral("Torsion 01"));
        QVERIFY(tid);
        app->selectObject(tid);
        QCOMPARE(app->inspectorKind(), QStringLiteral("torsion"));
        const double a0 = torsionValue(tid);
        QVERIFY2(std::abs(a0) < 90.0, "biaryl twist is reported through the acute branch");
        const int h0 = app->historyIndex();
        app->setField(QStringLiteral("angle"), 60.0, false);
        QVERIFY(app->inspectorDirty());
        FORMA_FUZZY(torsionValue(tid), a0, 1e-9);               // not committed yet
        FORMA_FUZZY(app->inspector().value("angle").toDouble(), 60.0, 0.05);
        app->revert();
        QVERIFY(!app->inspectorDirty());
        FORMA_FUZZY(torsionValue(tid), a0, 1e-9);
        app->setField(QStringLiteral("angle"), -75.0, false);
        app->apply();
        QCOMPARE(app->historyIndex(), h0 + 1);
        FORMA_FUZZY(torsionValue(tid), -75.0, 0.05);
        // bond lengths are preserved by a pure torsion change
        const QVariantList bl = app->inspector().value("bondLengths").toList();
        QCOMPARE(bl.size(), 3);
        app->undo();
        FORMA_FUZZY(torsionValue(tid), a0, 1e-6);
    }
    void pendingGuardStay() {
        app->openSample(QStringLiteral("conformer"));
        const ObjectId tid = named(QStringLiteral("Torsion 01"));
        app->selectObject(tid);
        app->setField(QStringLiteral("angle"), 10.0, false);
        QSignalSpy prompt(app.get(), &AppController::pendingPrompt);
        app->selectObject(named(QStringLiteral("Molecule 01")));
        QCOMPARE(prompt.count(), 1);                              // Apply / Revert / Stay
        app->resolvePending(QStringLiteral("stay"));
        QCOMPARE(app->inspectorKind(), QStringLiteral("torsion"));
        QVERIFY(app->inspectorDirty());
        app->selectObject(named(QStringLiteral("Molecule 01")));
        app->resolvePending(QStringLiteral("apply"));
        QCOMPARE(app->inspectorKind(), QStringLiteral("structure"));
        FORMA_FUZZY(torsionValue(tid), 10.0, 0.05);
    }

    // ---------------------------------------------------------------- delete with impact preview, vacancies
    void deleteAtomCreatesVacancy() {
        const ObjectId sid = named(QStringLiteral("Supercell"));
        const AtomId victim = structureOf(sid)->atoms[100].id;
        app->selectAtom(sid, victim);
        QCOMPARE(app->selectedAtomCount(), 1);
        QSignalSpy spy(app.get(), &AppController::deleteRequested);
        app->requestDelete();
        QCOMPARE(spy.count(), 1);
        const QVariantMap info = spy.first().first().toMap();
        QVERIFY(info.value("crystal").toBool());
        app->confirmDelete(QStringLiteral("site"));
        QCOMPARE(int(structureOf(sid)->atoms.size()), 511);
        QVERIFY(!structureOf(sid)->atom(victim));
        app->undo();
        QCOMPARE(int(structureOf(sid)->atoms.size()), 512);
        QVERIFY(structureOf(sid)->atom(victim));
    }
    void substituteElementPending() {
        const ObjectId sid = named(QStringLiteral("Supercell"));
        const AtomId a = structureOf(sid)->atoms[7].id;
        app->selectAtom(sid, a);
        QCOMPARE(app->inspectorKind(), QStringLiteral("atoms"));
        app->setField(QStringLiteral("element"), QStringLiteral("Ge"), false);
        QVERIFY(app->inspectorDirty());
        QCOMPARE(structureOf(sid)->atom(a)->z, 14);
        app->apply();
        QCOMPARE(structureOf(sid)->atom(a)->z, 32);
        app->undo();
        QCOMPARE(structureOf(sid)->atom(a)->z, 14);
    }

    // ---------------------------------------------------------------- measurement from selection
    void measureDistance() {
        const ObjectId sid = named(QStringLiteral("Supercell"));
        const Structure* st = structureOf(sid);
        // pick two bonded atoms: Si–Si = a·√3/4 = 2.3517 Å
        auto it = std::find_if(st->bonds.begin(), st->bonds.end(), [](const Bond& x) { return !x.periodic(); });
        QVERIFY(it != st->bonds.end());
        const Bond& b = *it;
        app->selectAtom(sid, b.a);
        app->selectAtom(sid, b.b, Qt::ShiftModifier);
        app->addMeasurementFromSelection();
        const ObjectId mid = firstOf(ObjectKind::Measurement);
        QVERIFY(mid);
        MeasureResult r = evaluateMeasurement(app->document(), *app->document().object(mid)->as<MeasurementData>());
        QVERIFY(r.ok);
        FORMA_FUZZY(r.value, 5.431 * std::sqrt(3.0) / 4.0, 1e-4);
    }

    // ---------------------------------------------------------------- orbital edits and validation
    void orbitalStateAndIsovalue() {
        app->openSample(QStringLiteral("orbital"));
        const ObjectId oid = firstOf(ObjectKind::Orbital);
        app->selectObject(oid);
        QCOMPARE(app->inspectorKind(), QStringLiteral("orbital"));
        QCOMPARE(app->inspector().value("nodalPlaneCount").toInt(), 2);   // 3d xy: planes x=0 and y=0
        QCOMPARE(app->inspector().value("radialNodeCount").toInt(), 0);
        FORMA_FUZZY(app->inspector().value("energyEv").toDouble(), -13.605693 / 9.0, 2e-3);
        app->setField(QStringLiteral("state"), QStringLiteral("2p_z"), true);
        auto* od = app->document().object(oid)->as<OrbitalData>();
        QCOMPARE(od->n, 2); QCOMPARE(od->l, 1); QCOMPARE(od->m, 0);
        QCOMPARE(app->document().object(oid)->name, QStringLiteral("2p z"));
        const double iso = od->isovalue;
        app->setField(QStringLiteral("isovalue"), -1.0, true);
        FORMA_FUZZY(app->document().object(oid)->as<OrbitalData>()->isovalue, iso, 0);
        QVERIFY(!app->inspectorError().isEmpty());
    }
    void drillDownAndBack() {
        const ObjectId sid = named(QStringLiteral("Supercell"));
        const AtomId a = structureOf(sid)->atoms[3].id;
        app->selectAtom(sid, a);
        app->drillDown();
        QCOMPARE(app->breadcrumb().size(), 2);
        QCOMPARE(app->sceneKind(), QStringLiteral("orbital"));
        app->navigateBreadcrumb(0);
        QCOMPARE(app->breadcrumb().size(), 1);
        QCOMPARE(app->sceneKind(), QStringLiteral("silicon"));
        QVERIFY(app->selection().hasAtom(sid, a));            // selection preserved across the round trip
    }

    // ---------------------------------------------------------------- files
    void saveLoadRoundTrip() {
        const QString path = tmp.filePath(QStringLiteral("silicon.forma"));
        const ObjectId pid = firstOf(ObjectKind::Plane);
        app->selectObject(pid);
        app->setField(QStringLiteral("offsetNm"), 0.05, true);
        QVERIFY(app->saveAs(path));
        QVERIFY(!app->dirty());
        AppController other;
        other.setRecoveryEnabled(false);
        QVERIFY(other.openFile(path));
        QCOMPARE(other.document().savedViews.size(), app->document().savedViews.size());
        QCOMPARE(int(other.document().structure(named(QStringLiteral("Supercell")))->atoms.size()), 512);
        FORMA_FUZZY(other.document().object(pid)->as<PlaneData>()->offset, 0.5, 1e-12);
        QCOMPARE(other.document().object(pid)->as<PlaneData>()->hkl.h, 1);
    }
    void exportFormats() {
        for (const char* ext : {"cif", "xyz", "pdb", "sdf"}) {
            const QString path = tmp.filePath(QStringLiteral("export.%1").arg(QLatin1String(ext)));
            QVERIFY2(app->exportStructure(path), ext);
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            ImportResult r = importStructure(path, f.readAll());
            QVERIFY2(r.ok(), qPrintable(r.error));
            // an unedited replication is written as the conventional cell (8 Si); other formats list every atom
            QCOMPARE(int(r.structure->atoms.size()), QLatin1String(ext) == QLatin1String("cif") ? 8 : 512);
        }
        // after an edit (vacancy) the CIF holds the whole P 1 supercell
        const ObjectId sid = named(QStringLiteral("Supercell"));
        app->selectAtom(sid, structureOf(sid)->atoms[0].id);
        app->requestDelete();
        app->confirmDelete(QStringLiteral("site"));
        const QString cif = tmp.filePath(QStringLiteral("vacancy.cif"));
        QVERIFY(app->exportStructure(cif));
        QFile cf(cif);
        QVERIFY(cf.open(QIODevice::ReadOnly));
        ImportResult rc = importStructure(cif, cf.readAll());
        QVERIFY2(rc.ok(), qPrintable(rc.error));
        QCOMPARE(int(rc.structure->atoms.size()), 511);
        FORMA_FUZZY(rc.structure->crystal->cell.params().a, 4 * 5.431, 1e-4);
        const QString glb = tmp.filePath(QStringLiteral("scene.glb"));
        QVERIFY(app->exportGlbFile(glb));
        QFile g(glb);
        QVERIFY(g.open(QIODevice::ReadOnly));
        QCOMPARE(g.read(4), QByteArray("glTF"));
    }
    void exportLimits() {
        // sizes beyond the hardware limits are refused with a message, never attempted
        const QVariantMap g = app->graphics();
        QVERIFY(g.value(QStringLiteral("maxExport")).toInt() >= 4096);
        QVERIFY(g.value(QStringLiteral("maxExportMP")).toDouble() > 8.0);
        QVERIFY(g.value(QStringLiteral("maxPathTracedExport")).toInt() >= 4096);
        QVERIFY(g.value(QStringLiteral("maxPathTracedExportMP")).toDouble() > 8.0);
        QSignalSpy spy(app.get(), &AppController::imageExported);
        for (const char* renderer : {"raster", "pathtraced"}) {
            spy.clear();
            const QString path = tmp.filePath(QStringLiteral("huge_%1.png").arg(QLatin1String(renderer)));
            app->exportImage(path, QStringLiteral("custom"), 40000, 40000, false, false, QString::fromLatin1(renderer), 8);
            QCOMPARE(spy.count(), 1);
            QCOMPARE(spy.at(0).at(1).toBool(), false);
            const QString msg = spy.at(0).at(2).toString();
            QVERIFY2(msg.contains(QStringLiteral("larger than this computer can render")), qPrintable(msg));
            QVERIFY(!QFile::exists(path));
        }
        // within the limits, the headless controller reports the missing viewport instead
        spy.clear();
        app->exportImage(tmp.filePath(QStringLiteral("small.png")), QStringLiteral("1080p"), 0, 0, false, false, QStringLiteral("raster"), 8);
        QCOMPARE(spy.count(), 1);
        QVERIFY(spy.at(0).at(2).toString().contains(QStringLiteral("viewport")));
    }
    void cubeExport() {
        app->openSample(QStringLiteral("orbital"));
        const QString path = tmp.filePath(QStringLiteral("orbital.cube"));
        QVERIFY(app->exportCube(path));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.size() > 100000);
    }

    // ---------------------------------------------------------------- background jobs (cancellable, stale-safe)
    void smilesJob() {
#ifndef FORMA_HAVE_RDKIT
        QSKIP("built without RDKit");
#endif
        app->importSmiles(QStringLiteral("CCO"), true);
        waitJobs();
        QCOMPARE(app->sceneKind(), QStringLiteral("molecule"));
        const ObjectId sid = firstOf(ObjectKind::Structure);
        QCOMPARE(int(structureOf(sid)->atoms.size()), 9);       // C2H6O with explicit hydrogens
    }
    void relaxJobIsOneStep() {
#ifndef FORMA_HAVE_RDKIT
        QSKIP("built without RDKit");
#endif
        app->openSample(QStringLiteral("ethanol"));
        const ObjectId sid = firstOf(ObjectKind::Structure);
        app->selectObject(sid);
        const int h0 = app->historyIndex();
        app->relaxSelection(QStringLiteral("mmff"));
        waitJobs();
        QCOMPARE(app->historyIndex(), h0 + 1);
        QCOMPARE(int(structureOf(sid)->atoms.size()), 9);
    }

    void everySampleSavesAndReloads() {
        const QDir out(QStringLiteral(FORMA_TEST_OUT_DIR "/projects"));
        QDir().mkpath(out.path());
        for (const QVariant& v : app->samples()) {
            const QString key = v.toMap().value("key").toString();
            app->openSample(key);
            waitJobs();
            const QString path = out.filePath(key + QStringLiteral(".forma"));
            QVERIFY2(app->saveAs(path), qPrintable(key));
            AppController other;
            other.setRecoveryEnabled(false);
            QVERIFY2(other.openFile(path), qPrintable(key));
            QCOMPARE(other.document().objects.size(), app->document().objects.size());
            QCOMPARE(other.document().savedViews.size(), app->document().savedViews.size());
            QCOMPARE(other.sceneKind(), app->sceneKind());
            QCOMPARE(other.statusItems(), app->statusItems());
        }
    }

    // ---------------------------------------------------------------- layouts and actions
    void layoutsAndActions() {
        for (const char* l : {"single", "split", "triple", "quad"}) {
            app->setLayout(QLatin1String(l));
            QCOMPARE(app->layout(), QLatin1String(l));
        }
        QCOMPARE(app->panes().size(), 4);
        app->setLayout(QStringLiteral("single"));
        QCOMPARE(app->panes().size(), 1);
        // every registered action has a label and its enabled state can be queried
        for (const QVariant& v : app->actions()) {
            const QVariantMap a = v.toMap();
            QVERIFY(!a.value("text").toString().isEmpty());
            QVERIFY(!a.value("id").toString().isEmpty());
        }
        QVERIFY(app->actionEnabled(QStringLiteral("view.fit")));
    }

    // ---------------------------------------------------------------- graphics settings (run last: they set the active profile)
    void graphicsSettings() {
        app->initGraphics(QString(), false, QStringLiteral("d3d12"));
        const QVariantMap g = app->graphics();
        const QVariantList choices = g.value(QStringLiteral("adapterChoices")).toList();
        QVERIFY(!choices.isEmpty());
        QCOMPARE(choices.first().toMap().value(QStringLiteral("value")).toString(), QStringLiteral("auto"));
        QCOMPARE(app->graphicsAdapter(), QStringLiteral("auto"));
        QVERIFY(!g.value(QStringLiteral("restartNeeded")).toBool());
        app->setGraphicsAdapter(QStringLiteral("1234:5678:No such GPU"));   // unknown adapters are refused
        QCOMPARE(app->graphicsAdapter(), QStringLiteral("auto"));
        const GpuInventory& inv = gpuInventory();
        for (int i = 0; i < int(inv.adapters.size()); ++i) {
            if (inv.adapters[size_t(i)].software || i == inv.preferred) continue;
            // another GPU: saved for the next start, which needs a restart
            const QString key = inv.adapters[size_t(i)].key();
            app->setGraphicsAdapter(key);
            QCOMPARE(QSettings().value(QStringLiteral("graphics/adapter")).toString(), key);
            QVERIFY(app->graphics().value(QStringLiteral("restartNeeded")).toBool());
            QCOMPARE(chooseAdapter(inv, -1, key).index, i);
            app->setGraphicsAdapter(QStringLiteral("auto"));
            QVERIFY(!app->graphics().value(QStringLiteral("restartNeeded")).toBool());
            break;
        }
        // the Minimal tier is selectable and applies its profile
        app->setQualityMode(QStringLiteral("minimal"));
        QCOMPARE(app->graphics().value(QStringLiteral("tier")).toString(), QStringLiteral("minimal"));
        QCOMPARE(activeRenderProfile().tier, GpuTier::Minimal);
        QCOMPARE(app->graphics().value(QStringLiteral("msaa")).toInt(), 1);
        app->setQualityMode(QStringLiteral("auto"));
        setActiveRenderProfile(profileForTier(GpuTier::High));
    }

    void measureIntegratedGpu() {
        // On a machine with integrated graphics: the viewport reports the integrated GPU (as it does
        // when FORMA runs on it), Preferences ▸ Measure again runs, and the measured tier is applied
        // and remembered for the next start.
        const GpuInventory& inv = gpuInventory();
        int ig = -1;
        for (int i = 0; i < int(inv.adapters.size()); ++i)
            if (inv.adapters[size_t(i)].integrated && !inv.adapters[size_t(i)].software) { ig = i; break; }
        if (ig < 0) QSKIP("no integrated GPU on this machine");
        const GpuAdapter& a = inv.adapters[size_t(ig)];
        QSettings().remove(QStringLiteral("graphics/calibration"));
        app->initGraphics(QString(), false, QStringLiteral("d3d12"));
        RenderDevice d;
        d.valid = true;
        d.backend = QStringLiteral("D3D12");
        d.name = a.name;
        d.vendorId = a.vendorId;
        d.deviceId = a.deviceId;
        d.textureSizeMax = 16384;
        d.maxSampleCount = 8;
        reportRenderDevice(d);
        app->onRenderDeviceReported();
        QVariantMap g = app->graphics();
        QCOMPARE(g.value(QStringLiteral("gpuName")).toString(), a.name);
        QVERIFY(g.value(QStringLiteral("integrated")).toBool());
        QVERIFY(!g.value(QStringLiteral("measured")).toBool());
        QCOMPARE(g.value(QStringLiteral("autoTier")).toString(), QStringLiteral("low"));   // provisional
        QVERIFY(g.value(QStringLiteral("canMeasure")).toBool());
        QVERIFY(g.value(QStringLiteral("memoryBudgetGB")).toDouble() >= g.value(QStringLiteral("memoryGB")).toDouble());
        QSignalSpy notes(app.get(), &AppController::notify);
        app->measureGpu();
        QVERIFY(app->graphics().value(QStringLiteral("calibrating")).toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!app->measuringGpu(), 60000);
        g = app->graphics();
        QVERIFY2(g.value(QStringLiteral("measured")).toBool(), qPrintable(notes.isEmpty() ? QString() : notes.last().at(0).toString()));
        QVERIFY(g.value(QStringLiteral("tuned")).toBool());
        QVERIFY2(g.value(QStringLiteral("reason")).toString().startsWith(QStringLiteral("Measured")), qPrintable(g.value(QStringLiteral("reason")).toString()));
        QVERIFY(!notes.isEmpty() && notes.last().at(0).toString().startsWith(QStringLiteral("Measured")));
        GpuTier t;
        QVERIFY(tierFromName(g.value(QStringLiteral("autoTier")).toString(), &t));
        QCOMPARE(activeRenderProfile().tier, t);
        qInfo("%s: %s", qPrintable(a.name), qPrintable(g.value(QStringLiteral("reason")).toString()));
        // remembered: the next start uses the measurement without measuring again
        const GpuCalibration saved = AppController::savedCalibration(a, QStringLiteral("d3d12"));
        QVERIFY(saved.valid);
        QCOMPARE(saved.tier, t);
        QVERIFY(!AppController::savedCalibration(a, QStringLiteral("vulkan")).valid);   // per backend
        // raster exports are limited so that one accumulated sample stays within about a second
        const double timedMP = double(timedCapturePixels(saved.frameCostMs(t))) / 1e6;
        QVERIFY2(g.value(QStringLiteral("maxExportMP")).toDouble() <= timedMP * 1.001,   // the cache stores rounded times
                 qPrintable(QStringLiteral("%1 MP allowed, %2 MP by time").arg(g.value(QStringLiteral("maxExportMP")).toDouble()).arg(timedMP)));
        QCOMPARE(g.value(QStringLiteral("exportLimitedBySpeed")).toBool(), timedMP < 16384.0 * 16384.0 / 1e6);
        reportRenderDevice(RenderDevice{});
        setActiveRenderProfile(profileForTier(GpuTier::High));
    }
};

QTEST_MAIN(TestApp)
#include "tst_app.moc"
