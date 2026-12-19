// GPU detection, NVIDIA performance tiers, integrated graphics, adapter choice, measured tiers,
// render profiles, hardware limits and the CUDA path tracer's agreement with the CPU reference.
#include "TestUtil.h"
#include "render/GpuCalibration.h"
#include "render/GpuInfo.h"
#include "render/PathTracer.h"
#include "render/PtCuda.h"
#include "render/SceneSnapshot.h"
#include "science/Samples.h"
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <limits>

using namespace forma;

Q_DECLARE_METATYPE(forma::GpuTier)
Q_DECLARE_METATYPE(forma::GpuAdapter)

namespace {

constexpr uint64_t MiB = 1ull << 20;

GpuAdapter nvidia(const char* name, int cores, int mhz, uint64_t memMiB, int ccMajor, int ccMinor, bool laptop = false) {
    GpuAdapter a;
    a.name = QString::fromLatin1(name);
    a.vendorId = 0x10DE;
    a.nvml = true;
    a.cudaCores = cores;
    a.maxGraphicsClockMHz = mhz;
    a.nvmlMemory = memMiB * MiB;
    a.dedicatedVideoMemory = memMiB * MiB;
    a.ccMajor = ccMajor;
    a.ccMinor = ccMinor;
    a.laptop = laptop;
    return a;
}

GpuAdapter other(const char* name, uint32_t vendor, uint32_t device, uint64_t dedicatedMiB, bool integrated, uint64_t sharedMiB = 16384) {
    GpuAdapter a;
    a.name = QString::fromLatin1(name);
    a.vendorId = vendor;
    a.deviceId = device;
    a.dedicatedVideoMemory = dedicatedMiB * MiB;
    a.sharedSystemMemory = sharedMiB * MiB;
    a.integrated = integrated;
    a.driverVersion = QStringLiteral("32.0.1.1");
    return a;
}

double meanLuma(const QImage& img) {
    const QImage im = img.convertToFormat(QImage::Format_RGB32);
    double sum = 0;
    for (int y = 0; y < im.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(im.constScanLine(y));
        for (int x = 0; x < im.width(); ++x) sum += 0.2126 * qRed(row[x]) + 0.7152 * qGreen(row[x]) + 0.0722 * qBlue(row[x]);
    }
    return sum / (double(im.width()) * im.height());
}

} // namespace

class TestGpu : public QObject {
    Q_OBJECT
private slots:
    // ------------------------------------------------------------------ classification
    void classify_data() {
        QTest::addColumn<GpuAdapter>("adapter");
        QTest::addColumn<GpuTier>("tier");
        // Core counts and memory are the published specifications. NVML reports the maximum
        // graphics clock, which sits above the advertised boost clock; the RTX 5090 row is the
        // value NVML reports on the development machine, the others are approximate. Cards near a
        // tier boundary are deliberately left out of this table.
        QTest::newRow("RTX 5090") << nvidia("NVIDIA GeForce RTX 5090", 21760, 3090, 32607, 12, 0) << GpuTier::Ultra;
        QTest::newRow("RTX 5080") << nvidia("NVIDIA GeForce RTX 5080", 10752, 3150, 16303, 12, 0) << GpuTier::Ultra;
        QTest::newRow("RTX 4090") << nvidia("NVIDIA GeForce RTX 4090", 16384, 3120, 24564, 8, 9) << GpuTier::Ultra;
        QTest::newRow("RTX 4070") << nvidia("NVIDIA GeForce RTX 4070", 5888, 2850, 12282, 8, 9) << GpuTier::High;
        QTest::newRow("RTX 3080") << nvidia("NVIDIA GeForce RTX 3080", 8704, 2100, 10240, 8, 6) << GpuTier::High;
        QTest::newRow("RTX 3070 Ti") << nvidia("NVIDIA GeForce RTX 3070 Ti", 6144, 2100, 8192, 8, 6) << GpuTier::Medium;
        QTest::newRow("RTX 4060") << nvidia("NVIDIA GeForce RTX 4060", 3072, 3000, 8188, 8, 9) << GpuTier::Medium;
        QTest::newRow("RTX 3060") << nvidia("NVIDIA GeForce RTX 3060", 3584, 2100, 12288, 8, 6) << GpuTier::Medium;
        QTest::newRow("RTX 2060") << nvidia("NVIDIA GeForce RTX 2060", 1920, 2100, 6144, 7, 5) << GpuTier::Low;
        QTest::newRow("GTX 1080 Ti") << nvidia("NVIDIA GeForce GTX 1080 Ti", 3584, 1900, 11264, 6, 1) << GpuTier::Medium;
        // laptop parts run well below their maximum clock: a laptop RTX 5090 is not an Ultra GPU
        QTest::newRow("RTX 5090 Laptop") << nvidia("NVIDIA GeForce RTX 5090 Laptop GPU", 10496, 2900, 24463, 12, 0, true) << GpuTier::High;
        QTest::newRow("RTX 5090 Laptop, desktop clocks") << nvidia("same silicon, no laptop derate", 10496, 2900, 24463, 12, 0) << GpuTier::Ultra;
        // memory floors pull fast GPUs with little memory down
        QTest::newRow("fast, 8 GB") << nvidia("synthetic", 21760, 3090, 8192, 12, 0) << GpuTier::High;
        QTest::newRow("fast, 6 GB") << nvidia("synthetic", 21760, 3090, 6144, 12, 0) << GpuTier::Medium;
        QTest::newRow("fast, 4 GB") << nvidia("synthetic", 21760, 3090, 4096, 12, 0) << GpuTier::Low;
        // pre-Turing GPUs are capped at Medium however fast they are (no CUDA path tracing)
        QTest::newRow("fast Pascal") << nvidia("synthetic", 8000, 2000, 16384, 6, 0) << GpuTier::Medium;
        // NVML unavailable: the tier falls back to memory alone
        GpuAdapter noNvml;
        noNvml.name = QStringLiteral("NVIDIA GPU without NVML");
        noNvml.vendorId = 0x10DE;
        noNvml.dedicatedVideoMemory = 24576 * MiB;
        QTest::newRow("no NVML, 24 GB") << noNvml << GpuTier::High;
        noNvml.dedicatedVideoMemory = 8192 * MiB;
        QTest::newRow("no NVML, 8 GB") << noNvml << GpuTier::Medium;
        noNvml.dedicatedVideoMemory = 4096 * MiB;
        QTest::newRow("no NVML, 4 GB") << noNvml << GpuTier::Low;
    }
    void classify() {
        QFETCH(GpuAdapter, adapter);
        QFETCH(GpuTier, tier);
        const GpuClass c = classifyGpu(adapter);
        if (c.tier != tier)
            QFAIL(qPrintable(QStringLiteral("%1 classified %2 (%3), expected %4").arg(adapter.name, tierName(c.tier), c.reason, tierName(tier))));
        QVERIFY(c.tuned);
        QVERIFY(!c.reason.isEmpty());
        QCOMPARE(c.measurable, adapter.cudaCores <= 0);   // specifications decide; without a core count a measurement does
    }

    void architectureAndThroughput() {
        const GpuAdapter a = nvidia("NVIDIA GeForce RTX 5090", 21760, 3090, 32607, 12, 0);
        QCOMPARE(a.architecture(), QStringLiteral("Blackwell"));
        FORMA_FUZZY(a.fp32Tflops(), 21760 * 2.0 * 3090 / 1e6, 1e-9);
        QCOMPARE(nvidia("x", 1, 1, 1, 8, 9).architecture(), QStringLiteral("Ada Lovelace"));
        QCOMPARE(nvidia("x", 1, 1, 1, 8, 6).architecture(), QStringLiteral("Ampere"));
        QCOMPARE(nvidia("x", 1, 1, 1, 7, 5).architecture(), QStringLiteral("Turing"));
        QCOMPARE(nvidia("x", 1, 1, 1, 6, 1).architecture(), QStringLiteral("Pascal"));
        const QString reason = classifyGpu(a).reason;
        QVERIFY2(reason.contains(QStringLiteral("21760 CUDA cores")) && reason.contains(QStringLiteral("32 GB")), qPrintable(reason));
    }

    void otherVendors() {
        // no vendor-neutral specifications: provisional tiers, replaced by a measurement
        GpuClass c = classifyGpu(other("AMD Radeon(TM) Graphics", 0x1002, 0x13C0, 2048, true));
        QCOMPARE(c.tier, GpuTier::Low);   // integrated
        QVERIFY(c.measurable && !c.tuned);
        QVERIFY2(c.reason.contains(QStringLiteral("Integrated")), qPrintable(c.reason));
        c = classifyGpu(other("Intel(R) Iris(R) Xe Graphics", 0x8086, 0x9A49, 128, true));
        QCOMPARE(c.tier, GpuTier::Low);
        QVERIFY(c.measurable);
        c = classifyGpu(other("AMD Radeon RX 7900 XTX", 0x1002, 0x744C, 24560, false));
        QCOMPARE(c.tier, GpuTier::High);  // discrete: standard settings until measured
        QVERIFY(c.measurable && !c.tuned);
        GpuAdapter warp = other("Microsoft Basic Render Driver", 0x1414, 0x008C, 0, false);
        warp.software = true;
        QCOMPARE(classifyGpu(warp).tier, GpuTier::Minimal);
        QVERIFY(!classifyGpu(warp).measurable);
        // software beats vendor: a software adapter is Minimal even if it claimed NVIDIA ids
        GpuAdapter fake = nvidia("x", 21760, 3090, 32607, 12, 0);
        fake.software = true;
        QCOMPARE(classifyGpu(fake).tier, GpuTier::Minimal);
    }

    void integratedMemoryBudget() {
        const uint64_t GiB = 1ull << 30;
        // discrete: video memory, whatever the shared figure
        const GpuAdapter n = nvidia("NVIDIA GeForce RTX 5090", 21760, 3090, 32607, 12, 0);
        QCOMPARE(renderMemoryBudget(n, 128 * GiB), n.videoMemory());
        // integrated with a small carve-out (typical Intel): carve-out + shared memory
        const GpuAdapter iris = other("Intel(R) Iris(R) Xe Graphics", 0x8086, 0x9A49, 128, true, 12000);
        QCOMPARE(renderMemoryBudget(iris, 16 * GiB), 8 * GiB);           // capped at half of 16 GB
        QCOMPARE(renderMemoryBudget(iris, 32 * GiB), (128 + 12000) * MiB); // below the cap: carve-out + shared
        QCOMPARE(renderMemoryBudget(iris, 0), (128 + 12000) * MiB);        // RAM unknown: no cap
        // integrated with a large firmware carve-out: never below the carve-out
        const GpuAdapter big = other("AMD Radeon(TM) Graphics", 0x1002, 0x13C0, 8192, true, 4096);
        QCOMPARE(renderMemoryBudget(big, 8 * GiB), 8192 * MiB);
        // more memory for captures than the carve-out alone allows
        QVERIFY(maxCaptureDimension(16384, renderMemoryBudget(iris, 16 * GiB)) > maxCaptureDimension(16384, iris.dedicatedVideoMemory));
    }

    void windowsGpuPreference() {
        QCOMPARE(parseGpuPreference(QStringLiteral("GpuPreference=1;")), 1);
        QCOMPARE(parseGpuPreference(QStringLiteral("SwapEffectUpgradeEnable=1;GpuPreference=2;")), 2);
        QCOMPARE(parseGpuPreference(QStringLiteral("gpupreference = 1")), 1);
        QCOMPARE(parseGpuPreference(QStringLiteral("GpuPreference=0;")), 0);
        QCOMPARE(parseGpuPreference(QStringLiteral("GpuPreference=7;")), 0);
        QCOMPARE(parseGpuPreference(QStringLiteral("SwapEffectUpgradeEnable=1;")), 0);
        QCOMPARE(parseGpuPreference(QString()), 0);
    }

    void adapterChoice() {
        GpuAdapter rtx = nvidia("NVIDIA GeForce RTX 5090", 21760, 3090, 32607, 12, 0);
        rtx.deviceId = 0x2B85;
        const GpuAdapter igpu = other("AMD Radeon(TM) Graphics", 0x1002, 0x13C0, 2048, true);
        GpuAdapter warp = other("Microsoft Basic Render Driver", 0x1414, 0x008C, 0, false);
        warp.software = true;
        GpuInventory inv;
        inv.adapters = {rtx, igpu, warp};
        inv.powerSaving = 1;
        AdapterChoice c = chooseAdapter(inv, -1, QString());
        QCOMPARE(c.index, 0);
        QCOMPARE(c.source, QStringLiteral("automatic"));
        QCOMPARE(chooseAdapter(inv, -1, QStringLiteral("auto")).index, 0);
        // Preferences: a saved adapter wins over the automatic choice; unknown keys are ignored
        c = chooseAdapter(inv, -1, igpu.key());
        QCOMPARE(c.index, 1);
        QCOMPARE(c.source, QStringLiteral("settings"));
        QCOMPARE(chooseAdapter(inv, -1, QStringLiteral("10de:2c02:A GPU that was removed")).index, 0);
        // --gpu wins over everything
        c = chooseAdapter(inv, 1, rtx.key());
        QCOMPARE(c.index, 1);
        QCOMPARE(c.source, QStringLiteral("command line"));
        QCOMPARE(chooseAdapter(inv, 7, QString()).index, 0);   // out of range: ignored
        // Windows' per-app setting: power saving picks the GPU Windows ranks lowest-power
        inv.windowsPreference = 1;
        c = chooseAdapter(inv, -1, QString());
        QCOMPARE(c.index, 1);
        QCOMPARE(c.source, QStringLiteral("windows"));
        QCOMPARE(chooseAdapter(inv, -1, rtx.key()).index, 0);   // an explicit FORMA choice still wins
        inv.windowsPreference = 2;
        c = chooseAdapter(inv, -1, QString());
        QCOMPARE(c.index, 0);
        QCOMPARE(c.source, QStringLiteral("windows"));
        // hybrid laptop: DXGI lists the integrated GPU first; the discrete NVIDIA GPU still wins
        GpuAdapter laptop = nvidia("NVIDIA GeForce RTX 4070 Laptop GPU", 4608, 2175, 8188, 8, 9, true);
        GpuInventory hybrid;
        hybrid.adapters = {other("Intel(R) Graphics", 0x8086, 0x7D55, 128, true), laptop};
        QCOMPARE(chooseAdapter(hybrid, -1, QString()).index, 1);
        // integrated + discrete without NVIDIA: discrete first (more memory is not enough on its own)
        GpuInventory amdOnly;
        amdOnly.adapters = {other("AMD Radeon(TM) 890M", 0x1002, 0x150E, 512, true, 65536), other("AMD Radeon RX 7600", 0x1002, 0x7480, 8176, false)};
        QCOMPARE(chooseAdapter(amdOnly, -1, QString()).index, 1);
        // integrated graphics only: the integrated GPU, never the software rasterizer
        GpuInventory igpuOnly;
        igpuOnly.adapters = {igpu, warp};
        QCOMPARE(chooseAdapter(igpuOnly, -1, QString()).index, 0);
        // stable keys across launches (LUIDs change on reboot)
        QCOMPARE(rtx.key(), QStringLiteral("10de:2b85:NVIDIA GeForce RTX 5090"));
    }

    // ------------------------------------------------------------------ measured tiers
    void calibrationBudgets() {
        QVERIFY(std::isinf(tierBudgetMs(GpuTier::Minimal)));
        FORMA_FUZZY(tierBudgetMs(GpuTier::Low), 1000.0 / 60.0, 1e-9);   // 1080p at 60 fps
        QVERIFY(tierBudgetMs(GpuTier::Low) > tierBudgetMs(GpuTier::Medium));
        QVERIFY(tierBudgetMs(GpuTier::Medium) > tierBudgetMs(GpuTier::High));
        QVERIFY(tierBudgetMs(GpuTier::High) > tierBudgetMs(GpuTier::Ultra));
        FORMA_FUZZY(tierBudgetMs(GpuTier::High), 1000.0 / 60.0 / 4.0, 1e-9);   // 4K at 60 fps
    }

    void calibrationDecision() {
        using V = std::vector<TierCost>;
        QCOMPARE(tierFromCosts(V{}), GpuTier::Minimal);
        // the development machine's integrated GPU (Vulkan): the orbital misses Low's budget
        QCOMPARE(tierFromCosts(V{{GpuTier::Minimal, 13.2, 40.2}, {GpuTier::Low, 14.9, 61.5}}), GpuTier::Minimal);
        // the development machine's RTX 5090 (Vulkan): every budget met
        QCOMPARE(tierFromCosts(V{{GpuTier::Minimal, 0.43, 0.51}, {GpuTier::Low, 0.45, 0.61}, {GpuTier::Medium, 0.48, 0.69},
                                 {GpuTier::High, 0.48, 0.77}, {GpuTier::Ultra, 0.56, 1.06}}), GpuTier::Ultra);
        // the heavier reference scene decides
        QCOMPARE(tierFromCosts(V{{GpuTier::Minimal, 3, 5}, {GpuTier::Low, 4, 8}, {GpuTier::Medium, 6, 12}}), GpuTier::Low);
        QCOMPARE(tierFromCosts(V{{GpuTier::Minimal, 3, 5}, {GpuTier::Low, 20, 8}}), GpuTier::Minimal);
        // nothing above a failed tier counts, and failed measurements stop the climb
        QCOMPARE(tierFromCosts(V{{GpuTier::Minimal, 3, 5}, {GpuTier::Low, 30, 30}, {GpuTier::Medium, 1, 1}}), GpuTier::Minimal);
        QCOMPARE(tierFromCosts(V{{GpuTier::Minimal, 3, 5}, {GpuTier::Low, 0, 0}, {GpuTier::Medium, 1, 1}}), GpuTier::Minimal);
    }

    void captureTimeLimit() {
        GpuCalibration c;
        QCOMPARE(c.frameCostMs(GpuTier::Minimal), -1.0);   // nothing measured
        c.costs = {{GpuTier::Minimal, 13.2, 40.2}, {GpuTier::Low, 14.9, 61.5}};
        FORMA_FUZZY(c.frameCostMs(GpuTier::Minimal), 40.2, 1e-9);
        FORMA_FUZZY(c.frameCostMs(GpuTier::Low), 61.5, 1e-9);
        // tiers above the highest measured one: 1.5x per tier
        FORMA_FUZZY(c.frameCostMs(GpuTier::Medium), 61.5 * 1.5, 1e-9);
        FORMA_FUZZY(c.frameCostMs(GpuTier::Ultra), 61.5 * 1.5 * 1.5 * 1.5, 1e-9);
        // failed measurements do not count
        c.costs = {{GpuTier::Minimal, 3, 5}, {GpuTier::Low, 0, 0}};
        FORMA_FUZZY(c.frameCostMs(GpuTier::Low), 7.5, 1e-9);

        // the development machine's integrated GPU at Minimal (40 ms per interactive 1080p frame):
        // one 8K still sample took about 1.3 s, so 8K exceeds the 1 s limit while 5K fits
        const qint64 igpu = timedCapturePixels(40.2);
        QVERIFY(igpu < qint64(7680) * 4320);
        QVERIFY(igpu > qint64(5120) * 2880);
        // the RTX 5090 at Ultra (about 1 ms): far beyond any texture limit
        QVERIFY(timedCapturePixels(1.06) > qint64(16384) * 16384);
        // no measurement, no time limit
        QCOMPARE(timedCapturePixels(-1), std::numeric_limits<qint64>::max());
    }

    void calibrationCache() {
        GpuCalibration c;
        c.valid = true;
        const GpuAdapter igpu = other("AMD Radeon(TM) Graphics", 0x1002, 0x13C0, 2048, true);
        c.key = calibrationKey(igpu, QStringLiteral("vulkan"));
        c.device = igpu.name;
        c.backend = QStringLiteral("vulkan");
        c.costs = {{GpuTier::Minimal, 13.2, 40.2}, {GpuTier::Low, 14.9, 61.5}};
        c.tier = GpuTier::Minimal;
        const GpuCalibration back = GpuCalibration::fromJson(c.toJson());
        QVERIFY(back.valid);
        QCOMPARE(back.key, c.key);
        QCOMPARE(back.costs.size(), size_t(2));
        FORMA_FUZZY(back.costs[1].orbitalMs, 61.5, 1e-9);
        QCOMPARE(back.tier, GpuTier::Minimal);   // re-derived from the costs
        const QString r = back.reason();
        QVERIFY2(r.contains(QStringLiteral("Minimal")) && r.contains(QStringLiteral("40.2")) && r.contains(QStringLiteral("Low would need 61.5")), qPrintable(r));
        // a stored tier that disagrees with its costs is not trusted
        QByteArray tampered = c.toJson();
        QVERIFY(tampered.contains("\"tier\":\"minimal\",\"valid\""));   // the top-level decision (keys are sorted)
        tampered.replace("\"tier\":\"minimal\",\"valid\"", "\"tier\":\"ultra\",\"valid\"");
        QCOMPARE(GpuCalibration::fromJson(tampered).tier, GpuTier::Minimal);
        QVERIFY(!GpuCalibration::fromJson(QByteArray("not json")).valid);
        // a new driver or another backend invalidates the cached measurement
        GpuAdapter updated = igpu;
        updated.driverVersion = QStringLiteral("32.0.1.2");
        QVERIFY(calibrationKey(updated, QStringLiteral("vulkan")) != c.key);
        QVERIFY(calibrationKey(igpu, QStringLiteral("d3d12")) != c.key);
        QCOMPARE(calibrationKey(igpu, QStringLiteral("Vulkan")), c.key);   // backend names are case-insensitive
    }

    void calibrationOnThisMachine_data() {
        QTest::addColumn<int>("index");
#ifdef Q_OS_WIN
        const GpuInventory& inv = gpuInventory();
        bool any = false;
        for (size_t i = 0; i < inv.adapters.size(); ++i) {
            const GpuAdapter& a = inv.adapters[i];
            if (a.software) continue;
            QTest::newRow(qPrintable(a.name + (a.integrated ? QStringLiteral(" (integrated)") : QString()))) << int(i);
            any = true;
        }
        if (!any) QTest::newRow("no hardware GPU") << -1;
#else
        QTest::newRow("not Windows") << -1;
#endif
    }
    void calibrationOnThisMachine() {
        QFETCH(int, index);
        if (index < 0) QSKIP("no hardware GPU to measure");
        const GpuAdapter& a = gpuInventory().adapters[size_t(index)];
        const GpuCalibration c = calibrateGpu(a, QStringLiteral("d3d12"));
        QVERIFY2(c.valid, qPrintable(c.error));
        QVERIFY2(c.elapsedMs < 20000, qPrintable(QStringLiteral("%1 ms").arg(c.elapsedMs)));
        QVERIFY(!c.costs.empty());
        QCOMPARE(c.costs.front().tier, GpuTier::Minimal);
        for (const TierCost& t : c.costs) QVERIFY(t.siliconMs > 0 && t.orbitalMs > 0);
        QCOMPARE(c.tier, tierFromCosts(c.costs));
        qInfo("%s: %s", qPrintable(a.name), qPrintable(c.reason()));
        const GpuClass spec = classifyGpu(a);
        if (!spec.measurable) {
            // where specifications exist, the measurement must agree with them within one tier
            const int d = std::abs(int(c.tier) - int(spec.tier));
            QVERIFY2(d <= 1, qPrintable(QStringLiteral("specifications %1, measured %2").arg(tierName(spec.tier), tierName(c.tier))));
        }
        // OpenGL without a surface is refused, not guessed
        QVERIFY(!calibrateGpu(a, QStringLiteral("opengl")).valid);
    }

    // ------------------------------------------------------------------ profiles
    void profilesAreMonotonic() {
        const GpuTier* tiers = kAllTiers;
        for (int i = 1; i < 5; ++i) {
            const RenderProfile a = profileForTier(tiers[i - 1]), b = profileForTier(tiers[i]);
            const QString n = tierName(tiers[i]);
            QVERIFY2(b.msaa >= a.msaa, qPrintable(n));
            QVERIFY2(b.shadowMapSize >= a.shadowMapSize, qPrintable(n));
            QVERIFY2(b.ssaoSamples >= a.ssaoSamples, qPrintable(n));
            QVERIFY2(b.accumFrames >= a.accumFrames, qPrintable(n));
            for (int k = 0; k < 3; ++k) QVERIFY2(b.volumeSteps[k] >= a.volumeSteps[k], qPrintable(n));
            for (int k = 0; k < 2; ++k) {
                QVERIFY2(b.orbitalGrid[k] >= a.orbitalGrid[k], qPrintable(n));
                QVERIFY2(b.grainPoints[k] >= a.grainPoints[k], qPrintable(n));
                QVERIFY2(b.cloudPoints[k] >= a.cloudPoints[k], qPrintable(n));
            }
            QVERIFY2(b.stillGridScale >= a.stillGridScale, qPrintable(n));
            QVERIFY2(b.isoGrid >= a.isoGrid, qPrintable(n));
            QVERIFY2(b.ptBounces >= a.ptBounces, qPrintable(n));
            QVERIFY2(b.minRenderScale >= a.minRenderScale, qPrintable(n));
            QVERIFY2(b.maxTargetHz >= a.maxTargetHz, qPrintable(n));
        }
        for (GpuTier t : kAllTiers) {
            const RenderProfile p = profileForTier(t);
            QCOMPARE(p.tier, t);
            QVERIFY(p.msaa == 1 || p.msaa == 2 || p.msaa == 4 || p.msaa == 8);
            QVERIFY(p.ssaoSamples >= 4 && p.ssaoSamples <= 32);   // ssao.frag loops to 32
            QVERIFY(p.volumeSteps[0] < p.volumeSteps[1] && p.volumeSteps[1] < p.volumeSteps[2]);
            QVERIFY(p.orbitalGrid[0] <= p.orbitalGrid[1]);
            QVERIFY(p.minRenderScale >= 0.35 && p.minRenderScale < 1.0);   // ViewportItem steps down to 0.35
            QVERIFY(p.maxTargetHz >= 60);
            QVERIFY(p.ptBounces >= 3);
        }
    }

    void highIsTheStandardProfile() {
        // The renderer's built-in defaults (used before detection finishes) are the High tier.
        const RenderProfile d, h = profileForTier(GpuTier::High);
        QCOMPARE(h.msaa, d.msaa);
        QCOMPARE(h.shadowMapSize, d.shadowMapSize);
        QCOMPARE(h.ssaoSamples, d.ssaoSamples);
        QCOMPARE(h.accumFrames, d.accumFrames);
        QCOMPARE(h.volumeSteps[2], d.volumeSteps[2]);
        QCOMPARE(h.orbitalGrid[1], d.orbitalGrid[1]);
        QCOMPARE(h.isoGrid, d.isoGrid);
        QCOMPARE(activeRenderProfile().tier, GpuTier::High);
    }

    void activeProfileGeneration() {
        const int g = activeRenderProfileGeneration();
        setActiveRenderProfile(profileForTier(GpuTier::Ultra));
        QCOMPARE(activeRenderProfileGeneration(), g + 1);
        QCOMPARE(activeRenderProfile().msaa, 8);
        setActiveRenderProfile(profileForTier(GpuTier::High));
        QCOMPARE(activeRenderProfile().tier, GpuTier::High);
    }

    // ------------------------------------------------------------------ hardware limits
    void captureLimits() {
        const uint64_t GiB = 1ull << 30;
        // more memory never shrinks the limit; the texture limit always caps it
        int prev = 0;
        for (uint64_t gb : {2ull, 4ull, 8ull, 12ull, 16ull, 24ull, 32ull, 48ull}) {
            const int d = maxCaptureDimension(32768, gb * GiB);
            QVERIFY(d >= prev);
            QVERIFY(d <= 32768 && d >= 16);
            // a square capture at that size fits the 45 % budget single-sampled
            QVERIFY(renderTargetBytesPerPixel(1, true) * double(d) * d <= 0.45 * double(gb * GiB) + 1);
            prev = d;
        }
        QCOMPARE(maxCaptureDimension(8192, 32 * GiB), 8192);
        QCOMPARE(maxCaptureDimension(16384, 0), maxCaptureDimension(16384, 4 * GiB));   // unknown = 4 GB
        // 32 GB: 8K at full MSAA; 16K square drops to single-sample
        QVERIFY(maxCaptureDimension(32768, 32 * GiB) >= 7680);
        QCOMPARE(captureSampleCount(8, 7680ll * 4320, 32 * GiB), 8);
        QCOMPARE(captureSampleCount(8, 16384ll * 16384, 32 * GiB), 1);
        // 8 GB: 4K keeps MSAA 8, 8K has to give some up
        QCOMPARE(captureSampleCount(8, 3840ll * 2160, 8 * GiB), 8);
        const int s8k = captureSampleCount(8, 7680ll * 4320, 8 * GiB);
        QVERIFY(s8k >= 1 && s8k < 8);
        QVERIFY(renderTargetBytesPerPixel(s8k, true) * 7680.0 * 4320 <= 0.45 * 8 * GiB);
        // sample counts only ever halve from the request
        for (qint64 px : {1ll << 20, 1ll << 24, 1ll << 26, 1ll << 28}) {
            const int s = captureSampleCount(4, px, 4 * GiB);
            QVERIFY(s == 1 || s == 2 || s == 4);
        }
        QVERIFY(renderTargetBytesPerPixel(8, false) > renderTargetBytesPerPixel(4, false));
        QVERIFY(renderTargetBytesPerPixel(1, true) > renderTargetBytesPerPixel(1, false));
    }

    void adapterMatching() {
        GpuInventory inv;
        GpuAdapter n = nvidia("NVIDIA GeForce RTX 5090", 21760, 3090, 32607, 12, 0);
        n.deviceId = 0x2B85;
        GpuAdapter amd;
        amd.name = QStringLiteral("AMD Radeon(TM) Graphics");
        amd.vendorId = 0x1002;
        amd.deviceId = 0x13C0;
        GpuAdapter warp;
        warp.name = QStringLiteral("Microsoft Basic Render Driver");
        warp.vendorId = 0x1414;
        warp.deviceId = 0x008C;
        warp.software = true;
        inv.adapters = {n, amd, warp};
        QCOMPARE(matchAdapter(inv, 0x10DE, 0x2B85, QStringLiteral("NVIDIA GeForce RTX 5090")), 0);
        QCOMPARE(matchAdapter(inv, 0x1002, 0x13C0, QString()), 1);
        QCOMPARE(matchAdapter(inv, 0x1414, 0x008C, QStringLiteral("Microsoft Basic Render Driver")), 2);
        QCOMPARE(matchAdapter(inv, 0x10DE, 0x9999, QString()), -1);
        // OpenGL: no PCI ids, only GL_RENDERER
        QCOMPARE(matchAdapter(inv, 0, 0, QStringLiteral("NVIDIA GeForce RTX 5090/PCIe/SSE2")), 0);
        QCOMPARE(matchAdapter(inv, 0, 0, QStringLiteral("AMD Radeon(TM) Graphics")), 1);
        QCOMPARE(matchAdapter(inv, 0, 0, QStringLiteral("Mesa llvmpipe")), -1);
    }

    // ------------------------------------------------------------------ detection on this machine
    void detection() {
        const GpuInventory& inv = gpuInventory();
#ifdef Q_OS_WIN
        QVERIFY2(!inv.adapters.empty(), "DXGI reported no adapters");
        QVERIFY(inv.preferred >= 0 && inv.preferred < int(inv.adapters.size()));
        const GpuAdapter& p = inv.adapters[size_t(inv.preferred)];
        bool anyHardware = false, anyNvidia = false;
        for (const GpuAdapter& a : inv.adapters) {
            anyHardware |= !a.software;
            anyNvidia |= a.isNvidia() && !a.software;
            QVERIFY2(!a.name.isEmpty(), "adapter without a name");
            // Windows' Basic Render Driver (no GPU driver installed) renders with WARP on the CPU
            if (a.vendorId == 0x1414 && a.deviceId == 0x8c) QVERIFY2(a.software, qPrintable(a.name));
            if (a.isNvidia() && a.nvml) {
                // NVML answered: the classifier has what it needs
                QVERIFY2(a.cudaCores > 0 && a.maxGraphicsClockMHz > 0 && a.ccMajor > 0, qPrintable(a.name));
                QVERIFY(a.videoMemory() > 0);
            }
        }
        if (anyHardware) QVERIFY2(!p.software, "a software rasterizer was preferred over a GPU");
        if (anyNvidia) QVERIFY2(p.isNvidia(), "an NVIDIA GPU is present but was not preferred");
        qInfo("preferred adapter: %s, tier %s (%s)", qPrintable(p.name), qPrintable(tierName(classifyGpu(p).tier)),
              qPrintable(classifyGpu(p).reason));
#endif
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(gpuInventoryJson(inv).toUtf8(), &err);
        QCOMPARE(err.error, QJsonParseError::NoError);
        QCOMPARE(doc.object().value(QStringLiteral("preferred")).toInt(), inv.preferred);
        QVERIFY(!inv.preferredSource.isEmpty());
#ifdef Q_OS_WIN
        QVERIFY(inv.physicalMemory > 0);
        for (const GpuAdapter& a : inv.adapters) {
            if (!a.software) QVERIFY2(!a.driverVersion.isEmpty(), qPrintable(a.name));
            if (a.integrated) {
                QVERIFY2(!a.isNvidia() || !a.nvml, "NVIDIA GPUs with NVML are discrete");
                QVERIFY(renderMemoryBudget(a, inv.physicalMemory) >= a.dedicatedVideoMemory);
                qInfo("integrated: %s, %llu MB carve-out, %llu MB budget", qPrintable(a.name), (unsigned long long)(a.dedicatedVideoMemory >> 20),
                      (unsigned long long)(renderMemoryBudget(a, inv.physicalMemory) >> 20));
            }
        }
        // a discrete GPU is preferred over integrated graphics unless the user or Windows asked otherwise
        bool anyDiscrete = false;
        for (const GpuAdapter& a : inv.adapters) anyDiscrete |= !a.software && !a.integrated;
        if (anyDiscrete && inv.preferredSource == QLatin1String("automatic")) QVERIFY(!inv.adapters[size_t(inv.preferred)].integrated);
#endif
    }

    // ------------------------------------------------------------------ CUDA path tracer
    void cudaDevice() {
        if (!ptcuda::compiledIn()) QSKIP("built without the CUDA path tracer");
        const ptcuda::DeviceInfo d = ptcuda::device(0);
        if (!d.available) QSKIP(qPrintable(QStringLiteral("no usable CUDA device: %1").arg(QString::fromStdString(d.reason))));
        QVERIFY(d.ccMajor * 10 + d.ccMinor >= 75);
        QVERIFY(d.multiprocessors > 0);
        QVERIFY(d.memory > 0);
        QVERIFY(!d.name.empty());
        QVERIFY(ptcuda::bytesPerPixel() > 0);
    }

    void cudaMatchesCpu_data() {
        QTest::addColumn<QString>("scene");
        QTest::addColumn<bool>("denoise");
        // silicon: spheres, cylinders, a translucent section sheet, ground and shadows;
        // orbital: the volume integrator; conformer: small molecule, many materials.
        for (const char* s : {"silicon", "orbital", "conformer"}) {
            QTest::newRow(s) << QString::fromLatin1(s) << false;
            QTest::newRow(qPrintable(QStringLiteral("%1/denoised").arg(QLatin1String(s)))) << QString::fromLatin1(s) << true;
        }
    }
    void cudaMatchesCpu() {
        QFETCH(QString, scene);
        QFETCH(bool, denoise);
        if (!ptcuda::compiledIn()) QSKIP("built without the CUDA path tracer");
        if (!ptcuda::device(0).available) QSKIP("no usable CUDA device");
        QString err;
        auto doc = makeSample(scene, &err);
        QVERIFY2(doc, qPrintable(err));
        SnapshotInput in;
        in.doc = doc.get();
        in.quality = 2;
        auto snap = buildSnapshot(in);
        const QSize size(480, 300);
        auto render = [&](bool gpu, QString* device) {
            PathTraceSettings s;
            s.samples = 32;
            s.adaptive = false;
            s.denoise = denoise;
            s.useGpu = gpu;
            s.maxBounces = 4;
            PathTracer pt(snap, doc->homeCamera, size, s);
            while (pt.pass()) {}
            *device = pt.device();
            if (pt.onGpu() != gpu) return QImage();
            return pt.image(true);
        };
        QString cpuName, gpuName;
        const QImage cpu = render(false, &cpuName);
        const QImage gpu = render(true, &gpuName);
        QVERIFY2(!cpu.isNull(), qPrintable(cpuName));
        QVERIFY2(!gpu.isNull(), qPrintable(QStringLiteral("CUDA tracer did not run (%1)").arg(gpuName)));
        QCOMPARE(gpu.size(), size);
        QVERIFY(gpuName.startsWith(QStringLiteral("CUDA")));
        QVERIFY(cpuName.startsWith(QStringLiteral("CPU")));
        const double a = meanLuma(cpu), b = meanLuma(gpu);
        const double rel = std::abs(b - a) / std::max(1.0, a);
        qInfo("%s%s: CPU %.3f, CUDA %.3f, relative %.4f%%", qPrintable(scene), denoise ? " (denoised)" : "", a, b, rel * 100);
        // Both devices run the same kernel source with the same per-pixel random streams; they
        // differ only by floating-point rounding (FMA contraction, division precision on CUDA).
        QVERIFY2(rel < 0.005, qPrintable(QStringLiteral("CPU %1 vs CUDA %2").arg(a).arg(b)));
    }
};

QTEST_MAIN(TestGpu)
#include "tst_gpu.moc"
