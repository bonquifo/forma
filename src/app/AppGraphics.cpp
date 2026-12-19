// Graphics: GPU detection, the adapter FORMA renders on, the automatic quality tier (NVIDIA
// specifications, or a measurement on integrated and other GPUs), the user's override, dynamic
// resolution, the path-tracing device and hardware export limits.
#include "AppController.h"
#include "render/GpuCalibration.h"
#include "render/PathTracer.h"
#include "render/PtCuda.h"
#include "render/ViewportItem.h"
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QOffscreenSurface>
#include <QSettings>
#include <QThread>
#include <QtConcurrent>
#include <algorithm>
#include <cmath>
#include <rhi/qrhi.h>

namespace forma {

// ------------------------------------------------------------------ measured tiers (cache)
static QString calibrationSettingsKey(const QString& key) {
    return QStringLiteral("graphics/calibration/") + QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex());
}

GpuCalibration AppController::savedCalibration(const GpuAdapter& a, const QString& backend) {
    const QString key = calibrationKey(a, backend);
    GpuCalibration c = GpuCalibration::fromJson(QSettings().value(calibrationSettingsKey(key)).toByteArray());
    if (!c.valid || c.key != key) return {};   // another driver or backend: measure again
    return c;
}

void AppController::saveCalibration(const GpuCalibration& c) {
    if (c.valid && !c.key.isEmpty()) QSettings().setValue(calibrationSettingsKey(c.key), c.toJson());
}

const GpuAdapter* AppController::currentAdapter() const {
    const GpuInventory& inv = gpuInventory();
    return m_adapter >= 0 && m_adapter < int(inv.adapters.size()) ? &inv.adapters[size_t(m_adapter)] : nullptr;
}

void AppController::loadCalibration() {
    const GpuAdapter* a = currentAdapter();
    m_calibration = a && !m_backend.isEmpty() ? savedCalibration(*a, m_backend) : GpuCalibration{};
}

// ------------------------------------------------------------------ setup
void AppController::initGraphics(const QString& sessionTier, bool automation, const QString& backend) {
    m_automation = automation;
    m_backend = backend.toLower();
    QSettings s;
    m_qualityMode = s.value(QStringLiteral("graphics/quality"), QStringLiteral("auto")).toString();
    GpuTier probe;
    if (m_qualityMode != QLatin1String("auto") && !tierFromName(m_qualityMode, &probe)) m_qualityMode = QStringLiteral("auto");
    m_dynamicResolution = s.value(QStringLiteral("graphics/dynamicResolution"), true).toBool();
    m_ptGpu = s.value(QStringLiteral("graphics/pathTraceGpu"), true).toBool();
    m_adapterSetting = s.value(QStringLiteral("graphics/adapter"), QStringLiteral("auto")).toString();
    if (!sessionTier.isEmpty() && sessionTier != QLatin1String("auto") && tierFromName(sessionTier, &probe)) m_sessionTier = sessionTier.toLower();
    const GpuInventory& inv = gpuInventory();
    m_adapter = inv.preferred;
    loadCalibration();
    classifyAdapter();
    applyGraphicsProfile();
    // CUDA probe (driver query only; contexts are created on first use). Path tracing uses an NVIDIA
    // GPU even when the viewport renders on integrated graphics.
    const ptcuda::DeviceInfo& cu = ptcuda::device(currentAdapter() ? currentAdapter()->luid : 0);
    const QString gpu = currentAdapter() ? currentAdapter()->name : QStringLiteral("unknown GPU");
    qInfo("FORMA: %s%s (%s choice), %s quality (%s); path tracing on %s", qPrintable(gpu),
          currentAdapter() && currentAdapter()->integrated ? " [integrated]" : "", qPrintable(inv.preferredSource),
          qPrintable(tierLabel(effectiveTier())), qPrintable(m_autoClass.reason),
          cu.available && m_ptGpu ? qPrintable(QStringLiteral("CUDA (%1)").arg(QString::fromStdString(cu.name))) : "the CPU");
}

void AppController::classifyAdapter() {
    if (m_renderDevice.valid && m_renderDevice.software) {
        m_autoClass = {GpuTier::Minimal, true, false, tr("Software rasterizer (no GPU acceleration)")};
        return;
    }
    if (const GpuAdapter* a = currentAdapter()) {
        m_autoClass = classifyGpu(*a);
        if (m_autoClass.measurable && m_calibration.valid) {
            m_autoClass.tier = m_calibration.tier;
            m_autoClass.tuned = true;
            m_autoClass.reason = m_calibration.reason();
        }
        return;
    }
    m_autoClass = {GpuTier::High, false, false, tr("GPU details unavailable: standard settings")};
}

GpuTier AppController::effectiveTier() const {
    GpuTier t;
    if (!m_sessionTier.isEmpty() && tierFromName(m_sessionTier, &t)) return t;
    if (m_qualityMode != QLatin1String("auto") && tierFromName(m_qualityMode, &t)) return t;
    return m_autoClass.tier;
}

void AppController::applyGraphicsProfile() {
    RenderProfile p = profileForTier(effectiveTier());
    if (const GpuAdapter* a = currentAdapter()) p.videoMemory = renderMemoryBudget(*a, gpuInventory().physicalMemory);
    const bool changed = m_appliedTier != int(p.tier);
    m_appliedTier = int(p.tier);
    setActiveRenderProfile(p);
    for (auto& [pane, vp] : m_viewports)
        if (vp) vp->setDynamicResolution(m_dynamicResolution && !m_automation);
    emit graphicsChanged();
    if (changed && m_snap) {
        scheduleSnapshot();   // orbital grid and point caps follow the tier
        for (auto& [pane, vp] : m_viewports) if (vp) vp->update();
    }
}

void AppController::onRenderDeviceReported() {
    const RenderDevice d = renderDevice();
    if (!d.valid || (d.name == m_renderDevice.name && d.backend == m_renderDevice.backend && d.valid == m_renderDevice.valid)) return;
    m_renderDevice = d;
    qInfo("FORMA: rendering with %s on %s (max texture %d, up to %dx MSAA, GPU timestamps %s)", qPrintable(d.backend), qPrintable(d.name),
          d.textureSizeMax, d.maxSampleCount, d.timestamps ? "on" : "off");
    const GpuInventory& inv = gpuInventory();
    const int idx = matchAdapter(inv, d.vendorId, d.deviceId, d.name);
    if (idx >= 0 && idx != m_adapter) {
        // OpenGL always renders on the GPU that drives the display, whatever FORMA asked for
        if (m_adapter >= 0)
            qWarning("FORMA: %s renders on %s, not on the chosen %s", qPrintable(d.backend), qPrintable(inv.adapters[size_t(idx)].name),
                     qPrintable(inv.adapters[size_t(m_adapter)].name));
        m_adapter = idx;
        loadCalibration();
    }
    const GpuTier before = m_autoClass.tier;
    classifyAdapter();
    if (m_autoClass.tier != before || idx >= 0) applyGraphicsProfile();
    else emit graphicsChanged();
}

// ------------------------------------------------------------------ user choices
void AppController::setQualityMode(const QString& mode) {
    GpuTier t;
    const QString m = mode.toLower();
    if (m != QLatin1String("auto") && !tierFromName(m, &t)) return;
    m_sessionTier.clear();   // an explicit choice replaces the --quality session override
    if (m == m_qualityMode) { applyGraphicsProfile(); return; }
    m_qualityMode = m;
    QSettings().setValue(QStringLiteral("graphics/quality"), m_qualityMode);
    applyGraphicsProfile();
    restartPathTrace();
}

void AppController::setGraphicsAdapter(const QString& key) {
    // "auto" or a GpuAdapter::key() of a hardware adapter; applied when FORMA next starts
    bool ok = key == QLatin1String("auto");
    for (const GpuAdapter& a : gpuInventory().adapters)
        if (!a.software && a.key() == key) ok = true;
    if (!ok || key == m_adapterSetting) return;
    m_adapterSetting = key;
    QSettings().setValue(QStringLiteral("graphics/adapter"), key);
    emit graphicsChanged();
}

void AppController::setDynamicResolution(bool on) {
    if (on == m_dynamicResolution) return;
    m_dynamicResolution = on;
    QSettings().setValue(QStringLiteral("graphics/dynamicResolution"), on);
    for (auto& [pane, vp] : m_viewports)
        if (vp) vp->setDynamicResolution(on && !m_automation);
    emit graphicsChanged();
}

void AppController::setPathTraceGpu(bool on) {
    if (on == m_ptGpu) return;
    m_ptGpu = on;
    QSettings().setValue(QStringLiteral("graphics/pathTraceGpu"), on);
    emit graphicsChanged();
    restartPathTrace();
}

bool AppController::canMeasureGpu() const {
    const GpuAdapter* a = currentAdapter();
    return a && !a->software && classifyGpu(*a).measurable && !m_backend.isEmpty() && m_backend != QLatin1String("d3d12-warp") &&
           !(m_renderDevice.valid && m_renderDevice.software);
}

void AppController::measureGpu() {
    if (m_calibrating || !canMeasureGpu()) return;
    const GpuAdapter a = *currentAdapter();
    const QString backend = m_backend;
    // OpenGL contexts need a surface created on the GUI thread; the rest runs on a worker thread
    QOffscreenSurface* surface = backend == QLatin1String("opengl") ? QRhiGles2InitParams::newFallbackSurface(QSurfaceFormat::defaultFormat()) : nullptr;
    m_calibrating = true;
    emit graphicsChanged();
    auto* watcher = new QFutureWatcher<GpuCalibration>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, surface, name = a.name] {
        const GpuCalibration c = watcher->result();
        watcher->deleteLater();
        delete surface;
        m_calibrating = false;
        if (c.valid) {
            saveCalibration(c);
            m_calibration = c;
            classifyAdapter();
            applyGraphicsProfile();
            emit notify(tr("Measured %1: %2 quality").arg(name, tierLabel(c.tier)), QStringLiteral("info"));
        } else {
            emit notify(tr("Could not measure the GPU: %1").arg(c.error), QStringLiteral("warning"));
            emit graphicsChanged();
        }
    });
    watcher->setFuture(QtConcurrent::run([a, backend, surface] { return calibrateGpu(a, backend, surface); }));
}

// ------------------------------------------------------------------ path tracing and exports
QString AppController::pathTraceDevice() const {
    if (!m_ptDevice.isEmpty()) return m_ptDevice;
    const ptcuda::DeviceInfo& cu = ptcuda::device();
    if (m_ptGpu && cu.available) return QStringLiteral("CUDA \u00B7 %1").arg(QString::fromStdString(cu.name));
    return QStringLiteral("CPU \u00B7 %1 threads").arg(QThread::idealThreadCount());
}

PathTraceSettings AppController::pathTraceSettings(const RenderSettings& r) const {
    PathTraceSettings s;
    s.samples = std::max(1, r.stillSamples);
    s.denoise = r.denoise;
    s.adaptive = r.adaptive;
    s.intensity = r.lightIntensity;
    s.softness = r.lightSoftness;
    s.useGpu = m_ptGpu;
    // deeper light paths where the GPU makes them affordable; the CPU keeps the standard depth
    const bool gpu = m_ptGpu && ptcuda::device().available;
    s.maxBounces = gpu ? activeRenderProfile().ptBounces : 3;
    return s;
}

qint64 AppController::maxExportPixels(bool pathTraced, bool* limitedBySpeed) const {
    if (limitedBySpeed) *limitedBySpeed = false;
    const GpuInventory& inv = gpuInventory();
    if (pathTraced) {
        const ptcuda::DeviceInfo& cu = ptcuda::device();
        if (m_ptGpu && cu.available) return qint64(double(cu.memory) * 0.55 / double(ptcuda::bytesPerPixel()));
        // CPU accumulation, denoise and resolve buffers: about 110 bytes per pixel of system memory
        const uint64_t ram = inv.physicalMemory ? inv.physicalMemory : (8ull << 30);
        return qint64(double(ram) * 0.4 / 110.0);
    }
    // integrated GPUs render into system memory: their budget is shared memory, not the carve-out
    const uint64_t budget = currentAdapter() ? renderMemoryBudget(*currentAdapter(), inv.physicalMemory) : 0;
    const int dim = maxCaptureDimension(m_renderDevice.textureSizeMax, budget);
    qint64 pixels = qint64(dim) * dim;
    // measured (integrated, non-NVIDIA) GPUs: also by time, so that one accumulated sample, one
    // GPU submission, stays near a second, well within the ~2 s after which Windows resets the GPU
    if (m_calibration.valid && currentAdapter() && classifyGpu(*currentAdapter()).measurable) {
        const qint64 timed = timedCapturePixels(m_calibration.frameCostMs(activeRenderProfile().tier));
        if (timed < pixels) {
            pixels = timed;
            if (limitedBySpeed) *limitedBySpeed = true;
        }
    }
    return pixels;
}

QSize AppController::maxExportSize(bool pathTraced) const {
    // per side: the GPU's texture limit (raster) and 16384, where PNG and QImage handling stay
    // practical; the total pixel count is limited separately by maxExportPixels()
    const int texMax = m_renderDevice.textureSizeMax > 0 ? m_renderDevice.textureSizeMax : 16384;
    const int side = pathTraced ? 16384 : std::min(texMax, 16384);
    return QSize(side, side);
}

// ------------------------------------------------------------------ QML summary
QVariantMap AppController::graphics() const {
    const GpuInventory& inv = gpuInventory();
    QVariantMap m;
    const GpuAdapter* cur = currentAdapter();
    const GpuAdapter a = cur ? *cur : GpuAdapter{};
    const double GB = double(1ull << 30);
    m[QStringLiteral("gpuName")] = cur ? a.name : (m_renderDevice.valid ? m_renderDevice.name : tr("Unknown GPU"));
    m[QStringLiteral("vendor")] = cur ? a.vendorName() : QString();
    m[QStringLiteral("nvidia")] = cur && a.isNvidia();
    m[QStringLiteral("integrated")] = a.integrated;
    m[QStringLiteral("architecture")] = a.architecture();
    m[QStringLiteral("memoryGB")] = double(a.videoMemory()) / GB;
    m[QStringLiteral("sharedMemoryGB")] = double(a.sharedSystemMemory) / GB;
    m[QStringLiteral("memoryBudgetGB")] = double(renderMemoryBudget(a, inv.physicalMemory)) / GB;
    m[QStringLiteral("cudaCores")] = a.cudaCores;
    m[QStringLiteral("tflops")] = a.fp32Tflops();
    m[QStringLiteral("computeCapability")] = a.ccMajor ? QStringLiteral("%1.%2").arg(a.ccMajor).arg(a.ccMinor) : QString();
    m[QStringLiteral("laptop")] = a.laptop;
    m[QStringLiteral("driver")] = a.isNvidia() && !inv.nvidiaDriver.isEmpty() ? inv.nvidiaDriver : a.driverVersion;
    m[QStringLiteral("autoTier")] = tierName(m_autoClass.tier);
    m[QStringLiteral("autoTierLabel")] = tierLabel(m_autoClass.tier);
    m[QStringLiteral("tuned")] = m_autoClass.tuned;
    m[QStringLiteral("reason")] = m_autoClass.reason;
    m[QStringLiteral("measured")] = m_autoClass.measurable && m_calibration.valid;
    m[QStringLiteral("measuredAt")] = m_calibration.measuredAt;
    m[QStringLiteral("canMeasure")] = canMeasureGpu();
    m[QStringLiteral("calibrating")] = m_calibrating;
    const GpuTier t = effectiveTier();
    m[QStringLiteral("tier")] = tierName(t);
    m[QStringLiteral("tierLabel")] = tierLabel(t);
    m[QStringLiteral("sessionOverride")] = !m_sessionTier.isEmpty();
    const RenderProfile p = activeRenderProfile();
    const int msaa = m_renderDevice.valid ? std::min(p.msaa, m_renderDevice.maxSampleCount) : p.msaa;
    m[QStringLiteral("msaa")] = msaa;
    m[QStringLiteral("shadowMap")] = p.shadowMapSize;
    m[QStringLiteral("ssaoSamples")] = p.ssaoSamples;
    m[QStringLiteral("accumFrames")] = p.accumFrames;
    m[QStringLiteral("volumeSteps")] = p.volumeSteps[2];
    m[QStringLiteral("maxOrbitalGrid")] = p.orbitalGrid[0];
    m[QStringLiteral("stillOrbitalGrid")] = p.orbitalGrid[1];
    m[QStringLiteral("minRenderScale")] = p.minRenderScale;
    m[QStringLiteral("maxTargetHz")] = p.maxTargetHz;
    m[QStringLiteral("renderDevice")] = m_renderDevice.name;
    m[QStringLiteral("backend")] = m_renderDevice.backend;
    m[QStringLiteral("textureMax")] = m_renderDevice.textureSizeMax;
    m[QStringLiteral("timestamps")] = m_renderDevice.timestamps;
    const ptcuda::DeviceInfo& cu = ptcuda::device();
    m[QStringLiteral("cudaAvailable")] = cu.available;
    m[QStringLiteral("cudaDevice")] = QString::fromStdString(cu.name);
    m[QStringLiteral("cudaReason")] = QString::fromStdString(cu.reason);
    m[QStringLiteral("cudaRuntime")] = cu.runtimeVersion ? QStringLiteral("%1.%2").arg(cu.runtimeVersion / 1000).arg((cu.runtimeVersion % 1000) / 10) : QString();
    m[QStringLiteral("ptBounces")] = pathTraceSettings(m_doc->render).maxBounces;
    const QSize rs = maxExportSize(false), ps = maxExportSize(true);
    m[QStringLiteral("maxExport")] = rs.width();
    bool exportBySpeed = false;
    m[QStringLiteral("maxExportMP")] = double(maxExportPixels(false, &exportBySpeed)) / 1e6;
    m[QStringLiteral("exportLimitedBySpeed")] = exportBySpeed;
    m[QStringLiteral("maxPathTracedExport")] = ps.width();
    m[QStringLiteral("maxPathTracedExportMP")] = double(maxExportPixels(true)) / 1e6;

    // adapter choice (applied at the next start)
    QVariantList adapters, choices;
    const AdapterChoice autoChoice = chooseAdapter(inv, -1, QStringLiteral("auto"));
    const QString autoName = autoChoice.index >= 0 ? inv.adapters[size_t(autoChoice.index)].name : tr("none");
    choices << QVariantMap{{QStringLiteral("value"), QStringLiteral("auto")},
                           {QStringLiteral("text"), autoChoice.source == QLatin1String("windows") ? tr("Automatic \u2014 Windows setting (%1)").arg(autoName)
                                                                                                    : tr("Automatic (%1)").arg(autoName)}};
    for (const GpuAdapter& g : inv.adapters) {
        if (g.software) continue;
        const QString mem = g.integrated ? tr("integrated") : tr("%1 GB").arg(double(g.videoMemory()) / GB, 0, 'f', 0);
        adapters << QStringLiteral("%1 (%2)").arg(g.name, mem);
        choices << QVariantMap{{QStringLiteral("value"), g.key()}, {QStringLiteral("text"), QStringLiteral("%1 \u00B7 %2").arg(g.name, mem)}};
    }
    m[QStringLiteral("adapters")] = adapters;
    m[QStringLiteral("adapterChoices")] = choices;
    m[QStringLiteral("adapterSetting")] = m_adapterSetting;
    m[QStringLiteral("adapterSource")] = inv.preferredSource;
    const int wanted = chooseAdapter(inv, -1, m_adapterSetting).index;
    m[QStringLiteral("restartNeeded")] = inv.preferredSource != QLatin1String("command line") && wanted != inv.preferred;
    // false when the backend could not use the chosen adapter (OpenGL follows the display's GPU)
    m[QStringLiteral("onChosenAdapter")] = m_adapter == inv.preferred;
    m[QStringLiteral("chosenAdapter")] = inv.preferred >= 0 ? inv.adapters[size_t(inv.preferred)].name : QString();
    return m;
}

} // namespace forma
