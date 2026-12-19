#include "GpuCalibration.h"
#include "Renderer.h"
#include "SceneSnapshot.h"
#include "science/Samples.h"
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOffscreenSurface>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <rhi/qrhi.h>
#if QT_CONFIG(vulkan)
#include <QVulkanFunctions>
#include <QVulkanInstance>
#endif

namespace forma {

namespace {
constexpr int kVersion = 1;               // bump when the reference frames or budgets change
constexpr QSize kSize(1920, 1080);
constexpr double kTimeLimitMs = 8000;     // stop climbing tiers after this (keeps the best so far)
}

double tierBudgetMs(GpuTier t) {
    const double frame60 = 1000.0 / 60.0;
    const double px1080 = 1920.0 * 1080.0;
    switch (t) {
    case GpuTier::Low: return frame60;                                   // 1080p at 60 fps
    case GpuTier::Medium: return frame60 * px1080 / (2560.0 * 1440.0);   // 1440p at 60 fps
    case GpuTier::High: return frame60 * px1080 / (3840.0 * 2160.0);     // 4K at 60 fps
    case GpuTier::Ultra: return 0.5 * frame60 * px1080 / (3840.0 * 2160.0); // 4K at 120 fps
    default: return std::numeric_limits<double>::infinity();
    }
}

GpuTier tierFromCosts(const std::vector<TierCost>& costs) {
    GpuTier best = GpuTier::Minimal;
    for (const TierCost& c : costs) {
        if (c.costMs() <= 0 || c.costMs() > tierBudgetMs(c.tier)) break;   // tiers above a failure are not considered
        best = std::max(best, c.tier);
    }
    return best;
}

double GpuCalibration::frameCostMs(GpuTier t) const {
    const TierCost* highest = nullptr;
    for (const TierCost& c : costs) {
        if (c.costMs() <= 0) continue;
        if (c.tier == t) return c.costMs();
        if (!highest || int(c.tier) > int(highest->tier)) highest = &c;
    }
    if (!highest) return -1;
    if (int(t) < int(highest->tier)) return highest->costMs();   // a gap below the highest: be conservative
    return highest->costMs() * std::pow(1.5, int(t) - int(highest->tier));
}

qint64 timedCapturePixels(double frameMs, double maxSampleMs) {
    constexpr double kStillFactor = 2.1;
    if (frameMs <= 0) return std::numeric_limits<qint64>::max();
    return qint64(maxSampleMs / (frameMs * kStillFactor) * 1920.0 * 1080.0);
}

QString calibrationKey(const GpuAdapter& a, const QString& backend) {
    return QStringLiteral("%1|%2|%3|v%4").arg(a.key(), a.driverVersion, backend.toLower()).arg(kVersion);
}

QString GpuCalibration::reason() const {
    if (!valid) return error.isEmpty() ? QStringLiteral("Not measured") : error;
    const TierCost* chosen = nullptr;
    const TierCost* next = nullptr;
    for (const TierCost& c : costs) {
        if (c.tier == tier) chosen = &c;
        else if (c.tier > tier && !next) next = &c;
    }
    QString r;
    if (chosen && tier != GpuTier::Minimal)
        r = QStringLiteral("Measured: %1 renders the reference scenes in %2 ms per 1080p frame (budget %3 ms)")
                .arg(tierLabel(tier)).arg(chosen->costMs(), 0, 'f', 1).arg(tierBudgetMs(tier), 0, 'f', 1);
    else if (chosen)
        r = QStringLiteral("Measured: %1 renders the reference scenes in %2 ms per 1080p frame").arg(tierLabel(tier)).arg(chosen->costMs(), 0, 'f', 1);
    else
        r = QStringLiteral("Measured: %1").arg(tierLabel(tier));
    if (next)
        r += QStringLiteral("; %1 would need %2 ms (budget %3 ms)").arg(tierLabel(next->tier)).arg(next->costMs(), 0, 'f', 1).arg(tierBudgetMs(next->tier), 0, 'f', 1);
    return r;
}

QByteArray GpuCalibration::toJson() const {
    QJsonObject o;
    o[QStringLiteral("valid")] = valid;
    o[QStringLiteral("key")] = key;
    o[QStringLiteral("device")] = device;
    o[QStringLiteral("backend")] = backend;
    o[QStringLiteral("driver")] = driver;
    o[QStringLiteral("measuredAt")] = measuredAt;
    o[QStringLiteral("gpuTimestamps")] = gpuTimestamps;
    o[QStringLiteral("tier")] = tierName(tier);
    o[QStringLiteral("elapsedMs")] = std::round(elapsedMs);
    if (!error.isEmpty()) o[QStringLiteral("error")] = error;
    QJsonArray arr;
    for (const TierCost& c : costs) {
        QJsonObject t;
        t[QStringLiteral("tier")] = tierName(c.tier);
        t[QStringLiteral("siliconMs")] = std::round(c.siliconMs * 1000) / 1000;
        t[QStringLiteral("orbitalMs")] = std::round(c.orbitalMs * 1000) / 1000;
        t[QStringLiteral("budgetMs")] = std::isfinite(tierBudgetMs(c.tier)) ? QJsonValue(std::round(tierBudgetMs(c.tier) * 100) / 100) : QJsonValue();
        arr.append(t);
    }
    o[QStringLiteral("costs")] = arr;
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

GpuCalibration GpuCalibration::fromJson(const QByteArray& json) {
    GpuCalibration c;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.isEmpty()) return c;
    c.key = o.value(QStringLiteral("key")).toString();
    c.device = o.value(QStringLiteral("device")).toString();
    c.backend = o.value(QStringLiteral("backend")).toString();
    c.driver = o.value(QStringLiteral("driver")).toString();
    c.measuredAt = o.value(QStringLiteral("measuredAt")).toString();
    c.gpuTimestamps = o.value(QStringLiteral("gpuTimestamps")).toBool();
    c.elapsedMs = o.value(QStringLiteral("elapsedMs")).toDouble();
    c.error = o.value(QStringLiteral("error")).toString();
    for (const QJsonValue& v : o.value(QStringLiteral("costs")).toArray()) {
        const QJsonObject t = v.toObject();
        TierCost tc;
        if (!tierFromName(t.value(QStringLiteral("tier")).toString(), &tc.tier)) continue;
        tc.siliconMs = t.value(QStringLiteral("siliconMs")).toDouble();
        tc.orbitalMs = t.value(QStringLiteral("orbitalMs")).toDouble();
        c.costs.push_back(tc);
    }
    // the stored tier is re-derived, so a change of budgets cannot leave a stale decision behind
    c.valid = o.value(QStringLiteral("valid")).toBool() && !c.costs.empty();
    c.tier = tierFromCosts(c.costs);
    return c;
}

// ============================================================================ measurement
namespace {

#if QT_CONFIG(vulkan)
VkPhysicalDevice physicalDeviceForLuid(QVulkanInstance& inst, uint64_t luid) {
    QVulkanFunctions* f = inst.functions();
    uint32_t n = 0;
    if (f->vkEnumeratePhysicalDevices(inst.vkInstance(), &n, nullptr) != VK_SUCCESS || n == 0) return VK_NULL_HANDLE;
    std::vector<VkPhysicalDevice> devs(n);
    f->vkEnumeratePhysicalDevices(inst.vkInstance(), &n, devs.data());
    auto props2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(inst.getInstanceProcAddr("vkGetPhysicalDeviceProperties2"));
    if (!props2) return VK_NULL_HANDLE;
    for (VkPhysicalDevice d : devs) {
        VkPhysicalDeviceIDProperties idp{};
        idp.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
        VkPhysicalDeviceProperties2 p2{};
        p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        p2.pNext = &idp;
        props2(d, &p2);
        if (!idp.deviceLUIDValid) continue;
        uint32_t lo = 0, hi = 0;
        std::memcpy(&lo, idp.deviceLUID, 4);
        std::memcpy(&hi, idp.deviceLUID + 4, 4);
        if (((uint64_t(hi) << 32) | lo) == luid) return d;
    }
    return VK_NULL_HANDLE;
}
#endif

struct Scene {
    std::unique_ptr<Document> doc;
    SnapshotPtr snap;
};

} // namespace

GpuCalibration calibrateGpu(const GpuAdapter& a, const QString& backendName, QOffscreenSurface* glSurface) {
    QElapsedTimer total;
    total.start();
    GpuCalibration out;
    const QString backend = backendName.toLower();
    out.key = calibrationKey(a, backend);
    out.backend = backend;
    out.driver = a.driverVersion;
    out.measuredAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    auto fail = [&](const QString& why) {
        out.valid = false;
        out.error = why;
        out.elapsedMs = total.nsecsElapsed() / 1e6;
        return out;
    };
    if (a.software) return fail(QStringLiteral("Software rasterizer: no GPU to measure"));

    // ---- a private QRhi on exactly this adapter
    const QRhi::Flags flags = QRhi::EnableTimestamps;
#if QT_CONFIG(vulkan)
    std::unique_ptr<QVulkanInstance> vk;
#endif
    std::unique_ptr<QRhi> rhi;
    if (backend == QLatin1String("vulkan")) {
#if QT_CONFIG(vulkan)
        vk = std::make_unique<QVulkanInstance>();
        vk->setApiVersion(QVersionNumber(1, 1));
        vk->setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
        if (!vk->create()) return fail(QStringLiteral("Vulkan instance unavailable"));
        QRhiVulkanInitParams params;
        params.inst = vk.get();
        QRhiVulkanNativeHandles h;
        h.physDev = physicalDeviceForLuid(*vk, a.luid);
        if (!h.physDev) return fail(QStringLiteral("Vulkan does not list this GPU"));
        rhi.reset(QRhi::create(QRhi::Vulkan, &params, flags, &h));
#else
        return fail(QStringLiteral("Vulkan support not built in"));
#endif
    } else if (backend == QLatin1String("d3d12")) {
#ifdef Q_OS_WIN
        QRhiD3D12InitParams params;
        QRhiD3D12NativeHandles h;
        h.adapterLuidLow = quint32(a.luid & 0xFFFFFFFFu);
        h.adapterLuidHigh = qint32(a.luid >> 32);
        rhi.reset(QRhi::create(QRhi::D3D12, &params, flags, &h));
#endif
    } else if (backend == QLatin1String("d3d11")) {
#ifdef Q_OS_WIN
        QRhiD3D11InitParams params;
        QRhiD3D11NativeHandles h;
        h.adapterLuidLow = quint32(a.luid & 0xFFFFFFFFu);
        h.adapterLuidHigh = qint32(a.luid >> 32);
        rhi.reset(QRhi::create(QRhi::D3D11, &params, flags, &h));
#endif
    } else if (backend == QLatin1String("opengl")) {
        if (!glSurface) return fail(QStringLiteral("OpenGL needs a surface from the GUI thread"));
        QRhiGles2InitParams params;
        params.format = QSurfaceFormat::defaultFormat();
        params.fallbackSurface = glSurface;
        rhi.reset(QRhi::create(QRhi::OpenGLES2, &params, flags));
    } else {
        return fail(QStringLiteral("Backend %1 is not measured").arg(backendName));
    }
    if (!rhi) return fail(QStringLiteral("Could not create a %1 device on %2").arg(backendName, a.name));
    const QRhiDriverInfo di = rhi->driverInfo();
    out.device = QString::fromUtf8(di.deviceName);
    if (di.deviceType == QRhiDriverInfo::CpuDevice) return fail(QStringLiteral("%1 renders on the CPU").arg(out.device));
    // OpenGL reports no PCI ids and follows the display's GPU, so check the renderer string
    const bool sameGpu = di.vendorId ? (uint32_t(di.vendorId) == a.vendorId && uint32_t(di.deviceId) == a.deviceId)
                                     : out.device.contains(a.name.trimmed(), Qt::CaseInsensitive);
    if (!sameGpu) return fail(QStringLiteral("%1 renders on %2, not on %3").arg(QString::fromLatin1(rhi->backendName()), out.device, a.name));
    out.gpuTimestamps = rhi->isFeatureSupported(QRhi::Timestamps);

    // ---- reference scenes: the launch silicon lattice and the 3d orbital
    Scene silicon, orbital;
    silicon.doc = makeSample(QStringLiteral("silicon"));
    orbital.doc = makeSample(QStringLiteral("orbital"));
    if (!silicon.doc || !orbital.doc) return fail(QStringLiteral("Reference scenes unavailable"));
    {
        SnapshotInput in;
        in.doc = silicon.doc.get();
        in.quality = 1;
        silicon.snap = buildSnapshot(in);
    }

    Renderer renderer;
    renderer.setRhi(rhi.get(), false);
    // One capture at `samples` = 1 is a complete viewport frame: shadow map, prepass, SSAO, main
    // pass, accumulation and post. Frame times come from GPU timestamps where the backend reports
    // them for offscreen frames (Direct3D reports the frame just finished, Vulkan the frame two
    // submissions back), otherwise from the wall clock (which also includes the readback).
    auto measure = [&](const Scene& s) -> double {
        constexpr int kFrames = 6;   // frame 0 warms up (pipelines, targets, uploads)
        constexpr int kFirstStamp = 3;   // stamps read after frame 3+ belong to frames 1+ even with two frames of latency
        double bestGpu = std::numeric_limits<double>::infinity(), bestWall = bestGpu;
        for (int i = 0; i < kFrames; ++i) {
            QRhiCommandBuffer* cb = nullptr;
            QElapsedTimer t;
            t.start();
            if (rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) return -1;
            CaptureRequest req;
            req.snap = s.snap;
            req.camera = s.doc->homeCamera;
            req.size = kSize;
            req.samples = 1;
            req.quality = 1;
            renderer.renderCapture(cb, req, [](int, QImage) {});
            if (rhi->endOffscreenFrame() != QRhi::FrameOpSuccess) return -1;
            const double wall = t.nsecsElapsed() / 1e6;
            const double gpu = cb->lastCompletedGpuTime() * 1000.0;
            if (i >= 1) bestWall = std::min(bestWall, wall);   // minima are robust to other work on the GPU
            if (i >= kFirstStamp && gpu > 0) bestGpu = std::min(bestGpu, gpu);
        }
        if (std::isfinite(bestGpu)) return bestGpu;
        out.gpuTimestamps = false;
        return bestWall;
    };

    const uint64_t budget = renderMemoryBudget(a, physicalMemoryBytes());
    for (GpuTier t : kAllTiers) {
        RenderProfile p = profileForTier(t);
        p.videoMemory = budget;
        renderer.setFixedProfile(p);
        SnapshotInput in;
        in.doc = orbital.doc.get();
        in.quality = 1;
        in.profile = &p;
        orbital.snap = buildSnapshot(in);   // orbital grid and grain follow the tier
        TierCost c;
        c.tier = t;
        c.siliconMs = measure(silicon);
        c.orbitalMs = c.siliconMs < 0 ? -1 : measure(orbital);
        if (c.siliconMs < 0 || c.orbitalMs < 0) {
            if (out.costs.empty()) return fail(QStringLiteral("Rendering the reference frames failed on %1").arg(out.device));
            break;
        }
        // a frame that skipped draws is not a measurement of FORMA's rendering
        if (renderer.hasFailedPipelines()) return fail(QStringLiteral("A FORMA shader does not compile on %1 (%2)").arg(out.device, backendName));
        out.costs.push_back(c);
        if (c.costMs() > tierBudgetMs(t) || total.nsecsElapsed() / 1e6 > kTimeLimitMs) break;
    }
    out.tier = tierFromCosts(out.costs);
    out.valid = true;
    out.elapsedMs = total.nsecsElapsed() / 1e6;
    return out;
}

} // namespace forma
