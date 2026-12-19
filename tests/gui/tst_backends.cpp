// Cross-backend rendering parity: the real executable renders the same scene with every
// graphics API available on this machine, and each image must match the Direct3D 12 one.
// Backend-specific state bugs render without any error or warning but with wrong lighting
// (for example D3D11 sampling unbound texture slots, or a stale Vulkan/D3D12 scissor that
// clipped the shadow map), so only an image comparison catches them. On machines with
// integrated graphics next to the default GPU, the same comparison runs on the integrated GPU
// (different vendor, driver and shader compiler).
#include <QDir>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTest>
#include <cmath>

class TestBackends : public QObject {
    Q_OBJECT

    struct Shot {
        QImage image;
        QString backend;  // as reported by the app, e.g. "vulkan", "d3d12-warp"
        QString device;   // the GPU that rendered, as reported by the app
        QString error;
    };
    QHash<QString, Shot> m_reference;  // per scene, rendered with D3D12

    // Viewport area of a 1280x800 window at scale 1 (between the side panels).
    static QRect viewportRect() { return QRect(250, 60, 780, 680); }

    static double luma(QRgb c) { return 0.299 * qRed(c) + 0.587 * qGreen(c) + 0.114 * qBlue(c); }

    struct Integrated {
        int index = -1;  // DXGI adapter index, as --gpu takes it
        QString name;
    };
    // Hardware integrated GPUs, from the app's own detection (--gpu-info).
    static QList<Integrated> integratedGpus() {
        QList<Integrated> out;
        QProcess p;
        p.start(QStringLiteral(FORMA_EXE), {QStringLiteral("--gpu-info")});
        if (!p.waitForFinished(60000) || p.exitCode() != 0) return out;
        const QJsonArray adapters = QJsonDocument::fromJson(p.readAllStandardOutput()).object().value(QStringLiteral("adapters")).toArray();
        for (int i = 0; i < adapters.size(); ++i) {
            const QJsonObject a = adapters[i].toObject();
            if (a.value(QStringLiteral("integrated")).toBool() && !a.value(QStringLiteral("software")).toBool())
                out.push_back({i, a.value(QStringLiteral("name")).toString()});
        }
        return out;
    }

    static Shot render(const QString& scene, const QString& backend, int gpu = -1) {
        Shot s;
        const QString dir = QStringLiteral(FORMA_TEST_OUT_DIR "/backends");
        QDir().mkpath(dir);
        const QString png = dir + QLatin1Char('/') + scene + QLatin1Char('_') + backend +
                            (gpu >= 0 ? QStringLiteral("_gpu%1").arg(gpu) : QString()) + QStringLiteral(".png");
        QFile::remove(png);
        QStringList args = {QStringLiteral("--screenshot"), png, QStringLiteral("--scene"), scene,
                            QStringLiteral("--size"), QStringLiteral("1280x800"), QStringLiteral("--scale"),
                            QStringLiteral("1"), QStringLiteral("--no-recovery"), QStringLiteral("--backend"), backend,
                            // same render profile on every adapter (WARP would detect as Low)
                            QStringLiteral("--quality"), QStringLiteral("high")};
        if (gpu >= 0) args << QStringLiteral("--gpu") << QString::number(gpu);
        QProcess p;
        p.start(QStringLiteral(FORMA_EXE), args);
        // A requested API that this machine cannot provide is reported at startup, and FORMA then
        // renders with another one: stop there instead of waiting for that image (slow on WARP).
        QElapsedTimer clock;
        clock.start();
        QByteArray errBytes;
        while (!p.waitForFinished(250)) {
            errBytes += p.readAllStandardError();
            const QRegularExpressionMatch fb = QRegularExpression(QStringLiteral("the ([\\w-]+) graphics API is not available"))
                                                   .match(QString::fromLocal8Bit(errBytes));
            if (fb.hasMatch()) {
                p.kill();
                p.waitForFinished();
                s.backend = QStringLiteral("none (%1 unavailable)").arg(fb.captured(1));
                return s;
            }
            if (clock.elapsed() > 240000) {
                p.kill();
                p.waitForFinished();
                s.error = QStringLiteral("FORMA did not finish");
                return s;
            }
        }
        errBytes += p.readAllStandardError();
        const QString err = QString::fromLocal8Bit(errBytes);
        if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
            s.error = QStringLiteral("FORMA exited with %1: %2").arg(p.exitCode()).arg(err);
            return s;
        }
        const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("backend ([\\w-]+)\\)")).match(err);
        s.backend = m.hasMatch() ? m.captured(1) : QString();
        const QRegularExpressionMatch d = QRegularExpression(QStringLiteral("rendering with [\\w-]+ on (.+) \\(max texture")).match(err);
        s.device = d.hasMatch() ? d.captured(1) : QString();
        s.image = QImage(png).convertToFormat(QImage::Format_RGB32);
        if (s.image.size() != QSize(1280, 800)) s.error = QStringLiteral("unexpected screenshot %1 (%2)").arg(png, err);
        return s;
    }

private slots:
    void initTestCase() {
#ifndef Q_OS_WIN
        QSKIP("the Direct3D reference backend is only available on Windows");
#endif
    }

    void parity_data() {
        QTest::addColumn<QString>("scene");
        QTest::addColumn<QString>("backend");
        QTest::addColumn<QString>("reported");
        // silicon: spheres, tubes, section mesh, ground, shadows, AO; orbital: volume pipeline.
        for (const char* scene : {"silicon", "orbital"}) {
            QTest::newRow(qPrintable(QStringLiteral("%1/d3d11").arg(QLatin1String(scene)))) << scene << "d3d11" << "d3d11";
            QTest::newRow(qPrintable(QStringLiteral("%1/vulkan").arg(QLatin1String(scene)))) << scene << "vulkan" << "vulkan";
            QTest::newRow(qPrintable(QStringLiteral("%1/opengl").arg(QLatin1String(scene)))) << scene << "opengl" << "opengl";
            QTest::newRow(qPrintable(QStringLiteral("%1/warp").arg(QLatin1String(scene)))) << scene << "warp" << "d3d12-warp";
        }
    }

    void parity() {
        QFETCH(QString, scene);
        QFETCH(QString, backend);
        QFETCH(QString, reported);
        const Shot& ref = reference(scene);
        if (!ref.error.isEmpty()) QFAIL(qPrintable(ref.error));
        if (ref.backend != QLatin1String("d3d12")) QSKIP("Direct3D 12 is not available on this machine");

        const Shot s = render(scene, backend);
        if (!s.error.isEmpty()) QFAIL(qPrintable(s.error));
        if (s.backend != reported) QSKIP(qPrintable(QStringLiteral("%1 is not available here (got %2)").arg(backend, s.backend)));
        // WARP must render on the software rasterizer, not on the GPU FORMA chose
        if (backend == QLatin1String("warp")) QVERIFY2(s.device.contains(QLatin1String("Basic Render Driver")), qPrintable(s.device));
        compare(ref, s, scene + QLatin1Char('/') + backend);
    }

    // The default render (discrete GPU, Direct3D 12) against the integrated GPU on each explicit
    // API. OpenGL is left out: it renders on the GPU that drives the display whatever FORMA asks.
    void integratedParity_data() {
        QTest::addColumn<QString>("scene");
        QTest::addColumn<QString>("backend");
        QTest::addColumn<int>("gpu");
        QTest::addColumn<QString>("name");
        const QList<Integrated> igpus = integratedGpus();
        if (igpus.isEmpty()) QTest::newRow("none") << QString() << QString() << -1 << QString();
        for (const Integrated& g : igpus)
            for (const char* scene : {"silicon", "orbital"})
                for (const char* backend : {"d3d12", "d3d11", "vulkan"})
                    QTest::newRow(qPrintable(QStringLiteral("%1/%2/gpu%3").arg(QLatin1String(scene), QLatin1String(backend)).arg(g.index)))
                        << scene << backend << g.index << g.name;
    }

    void integratedParity() {
        QFETCH(QString, scene);
        QFETCH(QString, backend);
        QFETCH(int, gpu);
        QFETCH(QString, name);
        if (gpu < 0) QSKIP("no integrated GPU on this machine");
        const Shot& ref = reference(scene);
        if (!ref.error.isEmpty()) QFAIL(qPrintable(ref.error));
        if (ref.backend != QLatin1String("d3d12")) QSKIP("Direct3D 12 is not available on this machine");
        if (ref.device == name) QSKIP("the integrated GPU is the default GPU here: nothing to compare against");

        const Shot s = render(scene, backend, gpu);
        if (!s.error.isEmpty()) QFAIL(qPrintable(s.error));
        if (s.backend != backend) QSKIP(qPrintable(QStringLiteral("%1 is not available on %2 (got %3)").arg(backend, name, s.backend)));
        QCOMPARE(s.device, name);  // rendered on the integrated GPU, not on the default one
        compare(ref, s, scene + QLatin1Char('/') + backend + QStringLiteral(" on ") + name);
    }

    // A 4K still with 16 accumulated samples on the integrated GPU: rendered in one GPU
    // submission this kept the GPU busy for over 4 s, Windows reset it, and the export crashed.
    // Captures now spread their samples over frames; the image must match the default GPU's.
    void integratedExport() {
        const QList<Integrated> igpus = integratedGpus();
        if (igpus.isEmpty()) QSKIP("no integrated GPU on this machine");
        auto exportStill = [](const QString& name, int gpu) -> QImage {
            const QString png = QStringLiteral(FORMA_TEST_OUT_DIR "/backends/") + name + QStringLiteral(".png");
            QFile::remove(png);
            QStringList args = {QStringLiteral("--export"), png, QStringLiteral("--export-size"), QStringLiteral("4k"),
                                QStringLiteral("--export-samples"), QStringLiteral("16"), QStringLiteral("--scene"), QStringLiteral("orbital"),
                                // the integrated GPU's own (measured) tier on both, where 4K fits its time limit
                                QStringLiteral("--quality"), QStringLiteral("minimal"), QStringLiteral("--no-recovery")};
            if (gpu >= 0) args << QStringLiteral("--gpu") << QString::number(gpu);
            QProcess p;
            p.start(QStringLiteral(FORMA_EXE), args);
            if (!p.waitForFinished(240000)) { p.kill(); qWarning("export did not finish"); return {}; }
            if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
                qWarning("export exited with %d: %s", p.exitCode(), p.readAllStandardError().constData());
                return {};
            }
            return QImage(png).convertToFormat(QImage::Format_RGB32);
        };
        const QImage ref = exportStill(QStringLiteral("export_default"), -1);
        QCOMPARE(ref.size(), QSize(3840, 2160));
        const QImage img = exportStill(QStringLiteral("export_integrated"), igpus.front().index);
        QCOMPARE(img.size(), QSize(3840, 2160));
        Shot a, b;
        a.image = ref;
        b.image = img;
        compare(a, b, QStringLiteral("4K export on ") + igpus.front().name, QRect(QPoint(0, 0), ref.size()));
    }

private:
    const Shot& reference(const QString& scene) {
        if (!m_reference.contains(scene)) m_reference.insert(scene, render(scene, QStringLiteral("d3d12")));
        return m_reference[scene];
    }

    static void compare(const Shot& ref, const Shot& s, const QString& what, QRect r = viewportRect()) {
        // Correct backends differ from D3D12 in at most ~0.1% of the viewport pixels (MSAA and
        // precision); the shadow-map and texture-binding defects changed 2.8% and 23%.
        double sumRef = 0, sumImg = 0;
        qint64 changed = 0;
        for (int y = r.top(); y <= r.bottom(); ++y) {
            const QRgb* a = reinterpret_cast<const QRgb*>(ref.image.constScanLine(y));
            const QRgb* b = reinterpret_cast<const QRgb*>(s.image.constScanLine(y));
            for (int x = r.left(); x <= r.right(); ++x) {
                const double la = luma(a[x]), lb = luma(b[x]);
                sumRef += la;
                sumImg += lb;
                if (std::abs(la - lb) > 16.0) ++changed;
            }
        }
        const double n = double(r.width()) * r.height();
        const double changedPct = 100.0 * changed / n;
        const double lumaPct = 100.0 * (sumImg - sumRef) / std::max(1.0, sumRef);
        qInfo("%s: %.2f%% of viewport pixels differ by more than 16 levels, mean luma %+.1f%%", qPrintable(what), changedPct, lumaPct);
        QVERIFY2(changedPct < 0.75, qPrintable(QStringLiteral("%1% of the viewport differs from the Direct3D 12 reference").arg(changedPct, 0, 'f', 2)));
        QVERIFY2(std::abs(lumaPct) < 5.0, qPrintable(QStringLiteral("mean viewport luma differs by %1%").arg(lumaPct, 0, 'f', 1)));
    }
};

QTEST_GUILESS_MAIN(TestBackends)
#include "tst_backends.moc"
