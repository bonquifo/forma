// File-format and project tests: round trips with warnings, bounded parsing,
// archive safety, migrations and GLB export.
#include "TestUtil.h"
#include "io/Formats.h"
#include "io/GlbExport.h"
#include "io/ProjectFile.h"
#include "science/Samples.h"
#include <QBuffer>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <private/qzipwriter_p.h>

using namespace forma;

namespace {
std::shared_ptr<Structure> load(const char* name) {
    ImportResult r = importStructure(QString::fromLatin1(name), readSampleResource(QString::fromLatin1(name)));
    if (!r.ok()) qFatal("load %s: %s", name, qPrintable(r.error));
    return r.structure;
}
void compareAtoms(const Structure& a, const Structure& b, double tol) {
    QCOMPARE(int(b.atoms.size()), int(a.atoms.size()));
    for (size_t i = 0; i < a.atoms.size(); ++i) {
        QCOMPARE(b.atoms[i].z, a.atoms[i].z);
        FORMA_FUZZY(length(b.atoms[i].pos - a.atoms[i].pos), 0.0, tol);
    }
}
} // namespace

class TestIO : public QObject {
    Q_OBJECT
private slots:
    void xyzRoundTrip() {
        auto s = load("ethanol.sdf");
        ExportResult x = writeXyz(*s);
        QVERIFY(x.ok());
        QVERIFY(!x.warnings.isEmpty());  // bonds are not stored in XYZ
        ImportResult r = readXyz(x.data);
        QVERIFY2(r.ok(), qPrintable(r.error));
        compareAtoms(*s, *r.structure, 1e-6);
        QCOMPARE(int(r.structure->bonds.size()), 8);
    }

    void sdfRoundTripKeepsChargeIsotopeAndBonds() {
        auto s = std::make_shared<Structure>(*load("ethanol.sdf"));
        s->atoms[2].charge = -1;
        s->atoms[3].isotope = 2;
        s->removeBond(s->bonds.back().id);  // drop the O–H bond: ethoxide-like
        s->finalize();
        ExportResult x = writeMol(*s, true);
        QVERIFY(x.ok());
        ImportResult r = readMol(x.data);
        QVERIFY2(r.ok(), qPrintable(r.error));
        compareAtoms(*s, *r.structure, 1e-4);
        QCOMPARE(r.structure->atoms[2].charge, -1);
        QCOMPARE(r.structure->atoms[3].isotope, 2);
        QCOMPARE(int(r.structure->bonds.size()), int(s->bonds.size()));
    }

    void pdbCrambin() {
        auto s = load("1crn.pdb");
        QCOMPARE(s->kind, StructureKind::Biomolecule);
        QCOMPARE(int(s->atoms.size()), 327);
        QVERIFY(s->bonds.size() > 300);
        int ca = 0;
        for (const Atom& a : s->atoms) ca += a.atomName == QLatin1String("CA");
        QCOMPARE(ca, 46);
        ExportResult x = writePdb(*s);
        QVERIFY(x.ok());
        ImportResult r = readPdb(x.data);
        QVERIFY2(r.ok(), qPrintable(r.error));
        compareAtoms(*s, *r.structure, 1e-3);
        QCOMPARE(r.structure->atoms[10].resName, s->atoms[10].resName);
    }

    void cifRoundTrip() {
        auto s = load("silicon.cif");
        ExportResult x = writeCif(*s);
        QVERIFY(x.ok());
        ImportResult r = readCif(x.data);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(int(r.structure->atoms.size()), 8);
        FORMA_FUZZY(r.structure->crystal->cell.params().a, 5.431, 1e-6);
        QVERIFY(x.data.contains("_forma_original_space_group"));
    }

    void malformedInputsFailCleanly() {
        QRandomGenerator rng(1234);
        for (const char* name : {"a.xyz", "a.sdf", "a.pdb", "a.cif", "a.mol"}) {
            for (int trial = 0; trial < 50; ++trial) {
                QByteArray junk(int(rng.bounded(1, 4000)), Qt::Uninitialized);
                for (char& c : junk) c = char(rng.bounded(9, 127));
                ImportResult r = importStructure(QString::fromLatin1(name), junk);
                if (r.ok()) QVERIFY(r.structure->atoms.size() < 100000);  // never explode
            }
        }
        ImportResult huge = readXyz("3000000\ncomment\nC 0 0 0\n");
        QVERIFY(!huge.ok());
        QVERIFY(!huge.error.isEmpty());
        ImportResult empty = importStructure("x.xyz", QByteArray());
        QVERIFY(!empty.ok());
    }

    void projectRoundTripAllSamples() {
        for (const SampleInfo& info : sampleCatalog()) {
            QString err;
            auto d = makeSample(info.key, &err);
            QVERIFY2(d, qPrintable(info.key + ": " + err));
            QByteArray bytes = saveProjectBytes(*d, &err);
            QVERIFY2(!bytes.isEmpty(), qPrintable(err));
            ProjectLoadResult r = loadProjectBytes(bytes);
            QVERIFY2(r.doc, qPrintable(info.key + ": " + r.error));
            QJsonObject a = documentToJson(*d), b = documentToJson(*r.doc);
            if (a != b) QFAIL(qPrintable(QStringLiteral("%1: JSON differs after round trip").arg(info.key)));
            QCOMPARE(r.doc->sources.size(), d->sources.size());
            for (size_t i = 0; i < d->sources.size(); ++i) QCOMPARE(r.doc->sources[i].bytes, d->sources[i].bytes);  // original input preserved
        }
    }

    void atomicSaveToDisk() {
        QTemporaryDir dir;
        auto d = makeSiliconStudy(2);
        QString path = dir.filePath("study.forma");
        QString err;
        QVERIFY2(saveProjectFile(*d, path, &err), qPrintable(err));
        QVERIFY(saveProjectFile(*d, path, &err));  // replace in place
        ProjectLoadResult r = loadProjectFile(path);
        QVERIFY2(r.doc, qPrintable(r.error));
        QCOMPARE(int(r.doc->structure(r.doc->firstOfKind(ObjectKind::Structure))->atoms.size()), 64);
        QVERIFY(!loadProjectFile(dir.filePath("missing.forma")).doc);
    }

    void archiveSafety() {
        QVERIFY(isSafeArchivePath("forma.json"));
        QVERIFY(isSafeArchivePath("volumes/12.f32"));
        QVERIFY(!isSafeArchivePath("../evil"));
        QVERIFY(!isSafeArchivePath("a/../../evil"));
        QVERIFY(!isSafeArchivePath("/abs"));
        QVERIFY(!isSafeArchivePath("C:/abs"));
        QVERIFY(!isSafeArchivePath("C:evil"));
        QVERIFY(!isSafeArchivePath("a\\b"));
        // archive with a traversal entry is rejected
        QByteArray buf;
        {
            QBuffer b(&buf);
            b.open(QIODevice::WriteOnly);
            QZipWriter w(&b);
            w.addFile("mimetype", "application/x-forma");
            w.addFile("forma.json", "{}");
            w.addFile("../escape.txt", "x");
            w.close();
        }
        ProjectLoadResult r = loadProjectBytes(buf);
        QVERIFY(!r.doc);
        QVERIFY(!r.error.isEmpty());
        // zip bomb: very compressible entry beyond the ratio limit
        QByteArray bomb;
        {
            QBuffer b(&bomb);
            b.open(QIODevice::WriteOnly);
            QZipWriter w(&b);
            w.setCompressionPolicy(QZipWriter::AlwaysCompress);
            w.addFile("mimetype", "application/x-forma");
            w.addFile("forma.json", QByteArray(64 << 20, ' '));
            w.close();
        }
        ProjectLimits lim;
        lim.maxCompressionRatio = 100;
        ProjectLoadResult rb = loadProjectBytes(bomb, lim);
        QVERIFY(!rb.doc);
        QVERIFY(!loadProjectBytes(QByteArray("not a zip")).doc);
    }

    void migrationFromV0() {
        auto d = makeSiliconStudy(1);
        QJsonObject j = documentToJson(*d);
        QCOMPARE(j["application"].toString(), QStringLiteral("FORMA " FORMA_VERSION));  // the version that wrote the file
        // synthesize a v0 file: "objects" was called "items", "hkl" was "miller"
        QJsonObject old = j;
        old["schemaVersion"] = 0;
        QJsonArray items = old.take("objects").toArray();
        for (int i = 0; i < items.size(); ++i) {
            QJsonObject o = items[i].toObject();
            QJsonObject data = o["data"].toObject();
            if (data.contains("hkl")) { data["miller"] = data.take("hkl"); o["data"] = data; items[i] = o; }
        }
        old["items"] = items;
        QStringList notes;
        int from = migrateProjectJson(old, &notes);
        QCOMPARE(from, 0);
        QVERIFY(!notes.isEmpty());
        QCOMPARE(old["schemaVersion"].toInt(), kProjectSchemaVersion);
        ProjectLoadResult r = documentFromJson(old, [](const QString&) { return QByteArray(); });
        QVERIFY2(r.doc, qPrintable(r.error));
        QCOMPARE(r.doc->object(r.doc->firstOfKind(ObjectKind::Plane))->as<PlaneData>()->hkl, (Miller{1, 1, 1}));
        QJsonObject future = j;
        future["schemaVersion"] = kProjectSchemaVersion + 1;
        ProjectLoadResult fr = documentFromJson(future, [](const QString&) { return QByteArray(); });
        QVERIFY(!fr.doc);
        QVERIFY(fr.error.contains("newer"));
    }

    void glbExport() {
        for (const char* key : {"silicon", "conformer", "orbital"}) {
            auto d = makeSample(QString::fromLatin1(key));
            GlbResult g = exportGlb(*d);
            QVERIFY2(g.ok(), qPrintable(g.error));
            QVERIFY(g.data.size() > 1000);
            QCOMPARE(g.data.left(4), QByteArray("glTF"));
            quint32 total = 0, jsonLen = 0;
            std::memcpy(&total, g.data.constData() + 8, 4);
            std::memcpy(&jsonLen, g.data.constData() + 12, 4);
            QCOMPARE(qsizetype(total), g.data.size());
            QCOMPARE(g.data.mid(16, 4), QByteArray("JSON"));
            QJsonParseError pe;
            QJsonDocument js = QJsonDocument::fromJson(g.data.mid(20, jsonLen), &pe);
            QVERIFY2(pe.error == QJsonParseError::NoError, qPrintable(pe.errorString()));
            QCOMPARE(js.object()["asset"].toObject()["version"].toString(), QStringLiteral("2.0"));
            QVERIFY(g.triangles > 100);
        }
    }
};

QTEST_GUILESS_MAIN(TestIO)
#include "tst_io.moc"
