// FORMA entry point: graphics backend selection (Vulkan by default, with a
// verified fallback), QML shell, and the command-line screenshot / benchmark modes.
#include "AppController.h"
#include "SavedViewsModel.h"
#include "UpdateInstall.h"
#include "Updater.h"
#include "render/GpuCalibration.h"
#include "render/GpuInfo.h"
#include "render/PathTracer.h"
#include "render/Picking.h"
#include "render/PtCuda.h"
#include "render/ViewportItem.h"
#include "science/Crystal.h"
#include "science/Samples.h"
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImageReader>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QOffscreenSurface>
#include <QSettings>
#include <QOpenGLContext>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickGraphicsConfiguration>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTimer>
#include <QVulkanInstance>
#include <rhi/qrhi.h>
#include <QVersionNumber>
#include <QVulkanFunctions>
#include <cstring>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <psapi.h>
#endif

using namespace forma;

#ifdef Q_OS_WIN
// Hybrid-graphics laptops (NVIDIA Optimus, AMD PowerXpress): run FORMA on the discrete GPU.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#ifndef FORMA_VERSION
#define FORMA_VERSION "1.1.0"
#endif

static QElapsedTimer g_startTimer;
static FILE* g_logFile = nullptr;

// Messages go to stderr (visible when launched from a terminal or test harness) and to a local
// log file (%LOCALAPPDATA%/FORMA/FORMA/forma.log) that is overwritten each launch. Nothing leaves the machine.
static void messageHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    const char* tag = type == QtDebugMsg ? "debug" : type == QtInfoMsg ? "info" : type == QtWarningMsg ? "warning" : type == QtCriticalMsg ? "critical" : "fatal";
    const QByteArray line = QStringLiteral("[%1] %2%3\n").arg(QString::fromLatin1(tag), msg,
        ctx.file && type != QtDebugMsg && type != QtInfoMsg ? QStringLiteral(" (%1:%2)").arg(QString::fromUtf8(ctx.file)).arg(ctx.line) : QString()).toUtf8();
    fputs(line.constData(), stderr);
    fflush(stderr);
    if (g_logFile) { fputs(line.constData(), g_logFile); fflush(g_logFile); }
}

static void openLogFile() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
#ifdef Q_OS_WIN
    _wfopen_s(&g_logFile, reinterpret_cast<const wchar_t*>(QDir(dir).filePath(QStringLiteral("forma.log")).utf16()), L"w");
#else
    g_logFile = fopen(QDir(dir).filePath(QStringLiteral("forma.log")).toLocal8Bit().constData(), "w");
#endif
}

// ------------------------------------------------------------------ adapter selection
// Qt picks the first adapter the API enumerates, which on multi-GPU systems is not necessarily the
// discrete NVIDIA GPU. FORMA chooses the adapter itself (GpuInfo) and tells Qt which one to use;
// an explicit QT_D3D_ADAPTER_INDEX / QT_VK_PHYSICAL_DEVICE_INDEX in the environment still wins.
static const GpuAdapter* g_adapter = nullptr;
static bool g_d3dAdapterIndexSet = false;   // QT_D3D_ADAPTER_INDEX comes from selectD3DAdapter()

static void selectD3DAdapter() {
    if (g_adapter && g_adapter->dxgiIndex >= 0 && !qEnvironmentVariableIsSet("QT_D3D_ADAPTER_INDEX")) {
        qputenv("QT_D3D_ADAPTER_INDEX", QByteArray::number(g_adapter->dxgiIndex));
        g_d3dAdapterIndexSet = true;
    }
}

// For Direct3D on WARP, Windows' software rasterizer: Qt honours its prefer-software flag only when
// no adapter index is requested, so the index FORMA set for the chosen GPU is taken back.
static void dropD3DAdapterIndex() {
    if (g_d3dAdapterIndexSet) {
        qunsetenv("QT_D3D_ADAPTER_INDEX");
        g_d3dAdapterIndexSet = false;
    }
}

#if QT_CONFIG(vulkan)
static void selectVulkanDevice(QVulkanInstance& inst) {
    if (!g_adapter || qEnvironmentVariableIsSet("QT_VK_PHYSICAL_DEVICE_INDEX")) return;
    QVulkanFunctions* f = inst.functions();
    uint32_t n = 0;
    if (f->vkEnumeratePhysicalDevices(inst.vkInstance(), &n, nullptr) != VK_SUCCESS || n == 0) return;
    std::vector<VkPhysicalDevice> devs(n);
    f->vkEnumeratePhysicalDevices(inst.vkInstance(), &n, devs.data());
    auto props2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(inst.getInstanceProcAddr("vkGetPhysicalDeviceProperties2"));
    int byLuid = -1, byId = -1;
    for (uint32_t i = 0; i < n; ++i) {
        VkPhysicalDeviceProperties p{};
        if (props2) {
            VkPhysicalDeviceIDProperties idp{};
            idp.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
            VkPhysicalDeviceProperties2 p2{};
            p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
            p2.pNext = &idp;
            props2(devs[i], &p2);
            p = p2.properties;
            if (idp.deviceLUIDValid) {
                uint32_t lo = 0, hi = 0;
                std::memcpy(&lo, idp.deviceLUID, 4);
                std::memcpy(&hi, idp.deviceLUID + 4, 4);
                if (((uint64_t(hi) << 32) | lo) == g_adapter->luid && byLuid < 0) byLuid = int(i);
            }
        } else {
            f->vkGetPhysicalDeviceProperties(devs[i], &p);
        }
        if (byId < 0 && p.vendorID == g_adapter->vendorId && p.deviceID == g_adapter->deviceId) byId = int(i);
    }
    const int idx = byLuid >= 0 ? byLuid : byId;
    if (idx >= 0) qputenv("QT_VK_PHYSICAL_DEVICE_INDEX", QByteArray::number(idx));
}
#endif

// ------------------------------------------------------------------ backend selection
// Each check creates the API's device (and throws it away) to prove that FORMA can render with it.
#if QT_CONFIG(vulkan)
static bool vulkanUsable() {
    // an instance and a usable device; selects the chosen adapter's physical device
    QVulkanInstance inst;
    inst.setApiVersion(QVersionNumber(1, 1));
    inst.setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
    if (!inst.create()) return false;
    selectVulkanDevice(inst);
    QRhiVulkanInitParams params;
    params.inst = &inst;
    return std::unique_ptr<QRhi>(QRhi::create(QRhi::Vulkan, &params)) != nullptr;
}
#endif

static bool openglUsable() {
    // OpenGL only when the driver offers 3.3 or newer (the shaders need GLSL 330)
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    QOffscreenSurface surface;
    surface.setFormat(fmt);
    surface.create();
    QOpenGLContext ctx;
    ctx.setFormat(fmt);
    return ctx.create() && ctx.format().version() >= qMakePair(3, 3);
}

#ifdef Q_OS_WIN
static bool d3d12Usable(bool software) {
    if (software) dropD3DAdapterIndex();
    QRhiD3D12InitParams params;
    return std::unique_ptr<QRhi>(QRhi::create(QRhi::D3D12, &params, software ? QRhi::PreferSoftwareRenderer : QRhi::Flags())) != nullptr;
}

static bool d3d11Usable() {
    QRhiD3D11InitParams params;
    return std::unique_ptr<QRhi>(QRhi::create(QRhi::D3D11, &params)) != nullptr;
}
#endif

static bool backendUsable(const QString& name) {
#if QT_CONFIG(vulkan)
    if (name == QLatin1String("vulkan")) return vulkanUsable();
#endif
#ifdef Q_OS_WIN
    if (name == QLatin1String("d3d12")) return d3d12Usable(false);
    if (name == QLatin1String("d3d11")) return d3d11Usable();
#endif
    if (name == QLatin1String("opengl")) return openglUsable();
    return false;
}

static QString useBackend(const QString& name) {
    if (name == QLatin1String("d3d12-warp")) {
        // Direct3D 12 on the WARP software rasterizer (no GPU driver needed).
        dropD3DAdapterIndex();
        qputenv("QSG_RHI_PREFER_SOFTWARE_RENDERER", "1");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D12);
    } else if (name == QLatin1String("vulkan")) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
    } else if (name == QLatin1String("d3d12")) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D12);
    } else if (name == QLatin1String("d3d11")) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    } else {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    }
    return name;
}

static QString probeBackend(const QString& requested) {
    selectD3DAdapter();
    if (requested == QLatin1String("warp")) return useBackend(QStringLiteral("d3d12-warp"));
    if (!requested.isEmpty() && requested != QLatin1String("auto")) {
        // A requested API that this machine cannot provide would leave the window without a
        // renderer (or, with OpenGL older than 3.3, with an empty viewport): choose another one.
        if (backendUsable(requested)) return useBackend(requested);
        qWarning("FORMA: the %s graphics API is not available on this machine; choosing one automatically",
                 qPrintable(requested));
    }
#if QT_CONFIG(vulkan)
    // Vulkan is the default when an instance and a usable device can actually be created.
    if (vulkanUsable()) return useBackend(QStringLiteral("vulkan"));
#endif
#ifdef Q_OS_WIN
    if (d3d12Usable(false)) return useBackend(QStringLiteral("d3d12"));
#endif
    if (openglUsable()) return useBackend(QStringLiteral("opengl"));
#ifdef Q_OS_WIN
    // No usable GPU driver: Direct3D 12 on WARP, Windows' software rasterizer. (Qt's bundled
    // Mesa llvmpipe only offers OpenGL 3.0, which cannot run FORMA's instanced pipelines.)
    if (d3d12Usable(true)) return useBackend(QStringLiteral("d3d12-warp"));
    // Last resort.
    if (d3d11Usable()) return useBackend(QStringLiteral("d3d11"));
#endif
    return useBackend(QStringLiteral("opengl"));
}

static double workingSetMB(bool peak) {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return double(peak ? pmc.PeakWorkingSetSize : pmc.WorkingSetSize) / (1024.0 * 1024.0);
#endif
    Q_UNUSED(peak);
    return 0;
}

static void useDarkTitleBar(QWindow* w) {
#ifdef Q_OS_WIN
    BOOL dark = TRUE;
    DwmSetWindowAttribute(HWND(w->winId()), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF caption = RGB(0x19, 0x1C, 0x21);
    DwmSetWindowAttribute(HWND(w->winId()), 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
#else
    Q_UNUSED(w);
#endif
}

static double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    size_t i = std::min(v.size() - 1, size_t(p * (v.size() - 1) + 0.5));
    return v[i];
}

int main(int argc, char* argv[]) {
    // "--apply-update": this FORMA.exe is a downloaded new version, started by the old one to put
    // itself in place of the program folder (UpdateInstall.cpp). No window, GPU or QML is involved.
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--apply-update") == 0) return update::runUpdateInstaller(argc, argv);
    g_startTimer.start();
    qInstallMessageHandler(messageHandler);
    // --scale is an absolute UI scale (1 = 100 %, 1.5 = 150 %), independent of the monitor's own
    // scaling, so screenshots and checks are reproducible. It must be applied before the app exists.
    for (int i = 1; i + 1 < argc; ++i)
        if (QByteArray(argv[i]) == "--scale") {
            qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
            qputenv("QT_SCALE_FACTOR", argv[i + 1]);
        }
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("FORMA"));
    QGuiApplication::setApplicationName(QStringLiteral("FORMA"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("FORMA"));
    QGuiApplication::setApplicationVersion(QStringLiteral(FORMA_VERSION));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/forma-app.svg")));
    openLogFile();

    QCommandLineParser cli;
    cli.setApplicationDescription(QStringLiteral("FORMA \u2014 atomic structure CAD"));
    cli.addHelpOption();
    cli.addVersionOption();
    QCommandLineOption optScreenshot(QStringLiteral("screenshot"), QStringLiteral("Render the UI to a PNG and exit."), QStringLiteral("file"));
    QCommandLineOption optScene(QStringLiteral("scene"), QStringLiteral("Sample scene to open (silicon, conformer, orbital, ...)."), QStringLiteral("key"));
    QCommandLineOption optSize(QStringLiteral("size"), QStringLiteral("Window size in logical pixels, e.g. 1586x992."), QStringLiteral("WxH"));
    QCommandLineOption optScale(QStringLiteral("scale"), QStringLiteral("Absolute UI scale, overriding the monitor setting (1 = 100%, 1.5 = 150%)."), QStringLiteral("factor"));
    QCommandLineOption optBench(QStringLiteral("benchmark"), QStringLiteral("Run the rendering benchmark and write JSON results."), QStringLiteral("file"));
    QCommandLineOption optAtoms(QStringLiteral("atoms"), QStringLiteral("Benchmark: build a silicon crystal with about N atoms."), QStringLiteral("N"));
    QCommandLineOption optFrames(QStringLiteral("frames"), QStringLiteral("Benchmark: frames to measure."), QStringLiteral("N"), QStringLiteral("300"));
    QCommandLineOption optBackend(QStringLiteral("backend"), QStringLiteral("Graphics backend: auto, vulkan, d3d12, opengl, warp (software), d3d11."), QStringLiteral("api"), QStringLiteral("auto"));
    QCommandLineOption optNoRecovery(QStringLiteral("no-recovery"), QStringLiteral("Disable autosave and crash recovery for this session."));
    QCommandLineOption optLayout(QStringLiteral("layout"), QStringLiteral("Viewport layout: single, split, triple, quad."), QStringLiteral("name"));
    QCommandLineOption optPathTrace(QStringLiteral("path-traced"), QStringLiteral("Screenshot: use the path-traced lighting model."));
    QCommandLineOption optSelect(QStringLiteral("select"), QStringLiteral("Screenshot: select the object with this name."), QStringLiteral("name"));
    QCommandLineOption optGpuInfo(QStringLiteral("gpu-info"), QStringLiteral("Print the detected GPUs, the quality tier and CUDA status as JSON and exit."));
    QCommandLineOption optGpu(QStringLiteral("gpu"), QStringLiteral("Render on this adapter (index from --gpu-info) instead of the automatic choice."), QStringLiteral("index"));
    QCommandLineOption optQuality(QStringLiteral("quality"), QStringLiteral("Graphics quality for this session: auto, ultra, high, medium, low, minimal."), QStringLiteral("tier"));
    QCommandLineOption optNavigate(QStringLiteral("navigate"), QStringLiteral("Benchmark: treat the orbit as user navigation (draft quality and dynamic resolution active)."));
    QCommandLineOption optExport(QStringLiteral("export"), QStringLiteral("Render this PNG with the image exporter, then exit (automation)."), QStringLiteral("file"));
    QCommandLineOption optExportSize(QStringLiteral("export-size"), QStringLiteral("--export size: 1080p, 1440p, 4k, 5k, 8k or WxH (default 4k)."), QStringLiteral("size"), QStringLiteral("4k"));
    QCommandLineOption optExportRenderer(QStringLiteral("export-renderer"), QStringLiteral("--export renderer: raster or pathtraced (default raster)."), QStringLiteral("name"), QStringLiteral("raster"));
    QCommandLineOption optExportSamples(QStringLiteral("export-samples"), QStringLiteral("--export samples per pixel (default 64 raster, 256 path traced)."), QStringLiteral("N"));
    QCommandLineOption optDialog(QStringLiteral("dialog"), QStringLiteral("Screenshot: open this dialog first (preferences, exportImage, about, shortcuts)."), QStringLiteral("name"));
    QCommandLineOption optCalibrate(QStringLiteral("calibrate"), QStringLiteral("Measure the GPU (reference frames per quality tier), print the result as JSON and exit."));
    QCommandLineOption optCheckUpdate(QStringLiteral("check-update"), QStringLiteral("Ask the release page whether a newer FORMA exists, print the result as JSON and exit."));
    QCommandLineOption optSettleTimeout(QStringLiteral("settle-timeout"), QStringLiteral("Screenshot: capture after this many seconds even if the scene has not settled (default 60)."), QStringLiteral("seconds"), QStringLiteral("60"));
    cli.addOptions({optScreenshot, optScene, optSize, optScale, optBench, optAtoms, optFrames, optBackend, optNoRecovery, optLayout, optPathTrace, optSelect,
                    optGpuInfo, optGpu, optQuality, optNavigate, optDialog, optCalibrate, optSettleTimeout, optCheckUpdate,
                    optExport, optExportSize, optExportRenderer, optExportSamples});
    cli.addPositionalArgument(QStringLiteral("file"), QStringLiteral("Project (.forma) or structure file to open."));
    cli.process(app);

    if (cli.isSet(optCheckUpdate)) {
        Updater u;
        QJsonObject o;
        o["current"] = u.currentVersion();
        o["releases"] = u.releasesUrl();
        if (u.configured()) {
            QEventLoop loop;
            QObject::connect(&u, &Updater::stateChanged, &loop, [&] { if (u.state() != QLatin1String("checking")) loop.quit(); });
            u.check(true);
            if (u.state() == QLatin1String("checking")) loop.exec();
            o["state"] = u.state();
            o["latest"] = u.latestVersion();
            o["updateAvailable"] = u.updateAvailable();
            if (u.state() == QLatin1String("error")) o["error"] = u.message();
            if (u.updateAvailable()) {
                const QString problem = u.installProblem();
                o["canInstall"] = problem.isEmpty();
                if (!problem.isEmpty()) o["installProblem"] = problem;
            }
        } else {
            o["state"] = QStringLiteral("error");
            o["error"] = QStringLiteral("this build has no update source (FORMA_UPDATE_URL is empty)");
        }
        fputs(QJsonDocument(o).toJson().constData(), stdout);
        fflush(stdout);
        return o["state"].toString() == QLatin1String("error") ? 1 : 0;
    }

    const bool exportMode = cli.isSet(optExport);
    const bool screenshotMode = cli.isSet(optScreenshot) && !exportMode;
    const bool benchMode = cli.isSet(optBench) && !exportMode;
    const bool automation = screenshotMode || benchMode || exportMode;

    // GPU inventory (DXGI, DXCore, NVML) and the adapter FORMA renders on: --gpu / FORMA_GPU, then
    // the adapter chosen in Preferences, then Windows' per-app graphics preference, then FORMA's choice
    bool forcedOk = false;
    int forcedGpu = cli.isSet(optGpu) ? cli.value(optGpu).toInt(&forcedOk) : qEnvironmentVariableIntValue("FORMA_GPU", &forcedOk);
    if (!forcedOk) forcedGpu = -1;
    const QString savedAdapter = automation ? QString() : QSettings().value(QStringLiteral("graphics/adapter"), QStringLiteral("auto")).toString();
    const GpuInventory& inventory = gpuInventory(forcedGpu, savedAdapter);
    if (inventory.preferred >= 0) g_adapter = &inventory.adapters[size_t(inventory.preferred)];
    if (cli.isSet(optGpuInfo)) {
        QJsonObject o = QJsonDocument::fromJson(gpuInventoryJson(inventory).toUtf8()).object();
        const uint64_t luid = g_adapter ? g_adapter->luid : 0;
        const ptcuda::DeviceInfo& cu = ptcuda::device(luid);
        QJsonObject c;
        c["compiledIn"] = ptcuda::compiledIn();
        c["available"] = cu.available;
        c["device"] = QString::fromStdString(cu.name);
        c["computeCapability"] = cu.available ? QStringLiteral("%1.%2").arg(cu.ccMajor).arg(cu.ccMinor) : QString();
        c["multiprocessors"] = cu.multiprocessors;
        c["memoryMB"] = double(cu.memory >> 20);
        c["runtimeVersion"] = cu.runtimeVersion;
        c["driverVersion"] = cu.driverVersion;
        if (!cu.reason.empty()) c["reason"] = QString::fromStdString(cu.reason);
        o["cuda"] = c;
        if (g_adapter) {
            GpuClass gc = classifyGpu(*g_adapter);
            if (gc.measurable) {
                // measurements cached by earlier runs, per backend; the default backend's one decides
                QJsonObject cal;
                bool applied = false;
                for (const char* be : {"vulkan", "d3d12", "d3d11", "opengl"}) {
                    const GpuCalibration c = AppController::savedCalibration(*g_adapter, QLatin1String(be));
                    if (!c.valid) continue;
                    cal[QLatin1String(be)] = QJsonDocument::fromJson(c.toJson()).object();
                    if (!applied) { gc.tier = c.tier; gc.reason = c.reason(); applied = true; }
                }
                o["calibration"] = cal;
            }
            const RenderProfile p = profileForTier(gc.tier);
            QJsonObject prof;
            prof["tier"] = tierName(p.tier);
            prof["msaa"] = p.msaa;
            prof["shadowMap"] = p.shadowMapSize;
            prof["ssaoSamples"] = p.ssaoSamples;
            prof["accumFrames"] = p.accumFrames;
            prof["volumeSteps"] = QJsonArray{p.volumeSteps[0], p.volumeSteps[1], p.volumeSteps[2]};
            prof["orbitalGrid"] = QJsonArray{p.orbitalGrid[0], p.orbitalGrid[1]};
            prof["minRenderScale"] = p.minRenderScale;
            prof["maxTargetHz"] = p.maxTargetHz;
            prof["pathTraceBounces"] = p.ptBounces;
            prof["reason"] = gc.reason;
            o["profile"] = prof;
        }
        fputs(QJsonDocument(o).toJson().constData(), stdout);
        fflush(stdout);
        return 0;
    }
    QString backendEnv = qEnvironmentVariable("FORMA_RHI_BACKEND");
    const QString backend = probeBackend(cli.isSet(optBackend) && cli.value(optBackend) != QLatin1String("auto") ? cli.value(optBackend) : backendEnv);
    {
        QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
        if (backend == QLatin1String("opengl")) {
            // FORMA's shaders are baked for GLSL 330 / ES 300. Without an explicit request, some
            // drivers (notably Mesa llvmpipe, the software fallback) hand out a legacy 2.1/3.0 context.
            fmt.setVersion(3, 3);
            fmt.setProfile(QSurfaceFormat::CoreProfile);
        }
        if (benchMode) fmt.setSwapInterval(0);
        QSurfaceFormat::setDefaultFormat(fmt);
    }

    // Measured quality tier for GPUs without NVIDIA specifications (integrated graphics, other
    // vendors): once per GPU, driver and backend, before the window opens. --calibrate forces it.
    if (g_adapter && !g_adapter->software && backend != QLatin1String("d3d12-warp")) {
        const bool measurable = classifyGpu(*g_adapter).measurable;
        const bool force = cli.isSet(optCalibrate);
        if (force || (measurable && !automation && !AppController::savedCalibration(*g_adapter, backend).valid)) {
            std::unique_ptr<QOffscreenSurface> surface;
            if (backend == QLatin1String("opengl")) surface.reset(QRhiGles2InitParams::newFallbackSurface(QSurfaceFormat::defaultFormat()));
            qInfo("FORMA: measuring %s with %s for the automatic quality tier", qPrintable(g_adapter->name), qPrintable(backend));
            const GpuCalibration c = calibrateGpu(*g_adapter, backend, surface.get());
            if (c.valid && measurable) AppController::saveCalibration(c);
            if (c.valid) qInfo("FORMA: %s (%.0f ms)", qPrintable(c.reason()), c.elapsedMs);
            else qWarning("FORMA: GPU measurement failed: %s", qPrintable(c.error));
            if (force) {
                QJsonObject o = QJsonDocument::fromJson(c.toJson()).object();
                o["adapter"] = g_adapter->name;
                o["integrated"] = g_adapter->integrated;
                o["measurable"] = measurable;
                o["applied"] = c.valid && measurable;   // NVIDIA GPUs with specifications keep their specification tier
                o["reason"] = c.reason();
                fputs(QJsonDocument(o).toJson().constData(), stdout);
                fflush(stdout);
                return c.valid ? 0 : 3;
            }
        }
    } else if (cli.isSet(optCalibrate)) {
        fputs("{\"valid\": false, \"error\": \"no hardware GPU to measure\"}\n", stdout);
        return 3;
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    qmlRegisterType<ViewportItem>("Forma", 1, 0, "Viewport");
    auto* controller = new AppController();
    controller->setRecoveryEnabled(!(automation || cli.isSet(optNoRecovery)));
    const bool navigateBench = benchMode && cli.isSet(optNavigate);
    controller->initGraphics(cli.value(optQuality), automation && !navigateBench, backend);
    qmlRegisterSingletonInstance("Forma", 1, 0, "App", controller);
    qmlRegisterSingletonInstance("Forma", 1, 0, "Updater", controller->updater());

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumbs"), ThumbnailProvider::instance());
    engine.addImageProvider(QStringLiteral("pathtrace"), PathTraceImageProvider::instance());
    engine.rootContext()->setContextProperty(QStringLiteral("graphicsBackend"), backend);
    engine.rootContext()->setContextProperty(QStringLiteral("automationMode"), automation);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(2); }, Qt::QueuedConnection);
    engine.loadFromModule("FormaUI", "Main");
    if (engine.rootObjects().isEmpty()) return 2;
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
    if (!window) return 2;
    useDarkTitleBar(window);
    {
        // GPU timestamps drive dynamic resolution (set before the scene graph initializes)
        QQuickGraphicsConfiguration gc = window->graphicsConfiguration();
        gc.setTimestamps(true);
        window->setGraphicsConfiguration(gc);
    }

    QSize logical(1586, 992);
    if (cli.isSet(optSize)) {
        const QStringList p = cli.value(optSize).split(QLatin1Char('x'));
        if (p.size() == 2) logical = QSize(p[0].toInt(), p[1].toInt());
    }
    if (automation) {
        // Frameless so the client area can be sized exactly (Windows clamps framed windows to the
        // monitor's maximum tracking size, which would cut a 4K capture short).
        window->setFlags(window->flags() | Qt::FramelessWindowHint);
        window->setMinimumSize(QSize(320, 240));
        window->resize(logical);
#ifdef Q_OS_WIN
        // Launchers such as CMake/CTest start children with SW_HIDE in STARTUPINFO, which Windows
        // applies to the first ShowWindow call. Automation needs an exposed window, so show it again.
        QTimer::singleShot(0, window, [window] {
            ShowWindow(reinterpret_cast<HWND>(window->winId()), SW_SHOWNOACTIVATE);
        });
#endif
    }
    if (cli.isSet(optLayout)) controller->setLayout(cli.value(optLayout));

    // open: positional file > --scene > launch scene (silicon)
    if (!cli.positionalArguments().isEmpty()) controller->openFile(cli.positionalArguments().constFirst());
    else if (benchMode && cli.isSet(optAtoms)) {
        const int target = std::max(8, cli.value(optAtoms).toInt());
        const int rep = std::max(1, int(std::round(std::cbrt(target / 8.0))));
        CrystalInfo ci = diamondCrystal(14, 5.431);
        ci.rep[0] = ci.rep[1] = ci.rep[2] = rep;
        auto s = buildSupercell(ci, QStringLiteral("Silicon"));
        auto d = documentForStructure(s, QStringLiteral("Silicon %1\u00B3 benchmark").arg(rep));
        controller->setDocument(std::move(d));
    } else if (cli.isSet(optScene)) controller->openSample(cli.value(optScene));

    if (cli.isSet(optSelect)) {
        const QString name = cli.value(optSelect);
        QTimer::singleShot(0, controller, [controller, name] {
            for (auto& [id, o] : controller->document().objects)
                if (o->name == name) { controller->selectObject(id); break; }
        });
    }
    if (cli.isSet(optPathTrace)) QTimer::singleShot(0, controller, [controller] { controller->setLightingModel(QStringLiteral("pathtraced")); });
    if (screenshotMode && cli.isSet(optDialog)) {
        // in-app dialogs only (native file dialogs cannot be captured by grabWindow)
        const QString name = cli.value(optDialog);
        static const QStringList allowed = {QStringLiteral("preferences"), QStringLiteral("exportImage"), QStringLiteral("about"), QStringLiteral("shortcuts")};
        if (!allowed.contains(name)) {
            fprintf(stderr, "--dialog: unknown dialog '%s' (preferences, exportImage, about, shortcuts)\n", qPrintable(name));
            return 2;
        }
        QTimer::singleShot(300, controller, [controller, name] { emit controller->requestDialog(name); });
    }

    // ---------------------------------------------------------------- screenshot mode
    if (screenshotMode) {
        const QString out = cli.value(optScreenshot);
        bool limitOk = false;
        const int limitS = cli.value(optSettleTimeout).toInt(&limitOk);
        const qint64 settleLimitMs = 1000 * qint64(limitOk && limitS > 0 ? limitS : 60);
        auto* poll = new QTimer(&app);
        auto* elapsed = new QElapsedTimer;
        elapsed->start();
        int stableTicks = 0;
        QObject::connect(poll, &QTimer::timeout, &app, [=, &app]() mutable {
            bool ready = controller->settled();
            if (controller->pathTracing()) ready = ready && controller->pathTraceSamples() >= std::min(controller->pathTraceTarget(), 64);
            stableTicks = ready ? stableTicks + 1 : 0;
            if ((stableTicks >= 4 && elapsed->elapsed() > 2500) || elapsed->elapsed() > settleLimitMs) {
                poll->stop();
                QImage img = window->grabWindow();
                QDir().mkpath(QFileInfo(out).absolutePath());
                const bool ok = !img.isNull() && img.save(out);
                // after --settle-timeout the window is grabbed even if the scene never settled; say which it was
                fprintf(stderr, "screenshot %s %dx%d (dpr %.2f, backend %s): %s, %s after %.1f s\n", qPrintable(out), img.width(),
                        img.height(), window->effectiveDevicePixelRatio(), qPrintable(backend), ok ? "ok" : "FAILED",
                        stableTicks >= 4 ? "settled" : "NOT settled", elapsed->elapsed() / 1000.0);
                app.exit(ok ? 0 : 3);
            }
        });
        poll->start(150);
    }

    // ---------------------------------------------------------------- export mode
    if (exportMode) {
        const QString out = QFileInfo(cli.value(optExport)).absoluteFilePath();
        QString mode = cli.value(optExportSize).toLower();
        int w = 0, h = 0;
        if (const QStringList p = mode.split(QLatin1Char('x')); p.size() == 2) {
            w = p[0].toInt();
            h = p[1].toInt();
            mode = QStringLiteral("custom");
        }
        const QString renderer = cli.value(optExportRenderer) == QLatin1String("pathtraced") ? QStringLiteral("pathtraced") : QStringLiteral("raster");
        const int samples = cli.isSet(optExportSamples) ? cli.value(optExportSamples).toInt() : (renderer == QLatin1String("pathtraced") ? 256 : 64);
        auto* timer = new QElapsedTimer;
        QObject::connect(controller, &AppController::imageExported, &app, [=, &app](const QString& path, bool ok, const QString& message) {
            const QSize img = QImageReader(path).size();   // header only (large exports exceed QImage's default allocation limit)
            fprintf(stderr, "export %s %dx%d (%s, %d spp, backend %s) in %.0f ms: %s%s%s\n", qPrintable(path), img.width(), img.height(),
                    qPrintable(renderer), samples, qPrintable(backend), timer->nsecsElapsed() / 1e6, ok ? "ok" : "FAILED",
                    ok ? "" : " - ", ok ? "" : qPrintable(message));
            app.exit(ok ? 0 : 3);
        });
        auto* poll = new QTimer(&app);
        auto* elapsed = new QElapsedTimer;
        elapsed->start();
        QObject::connect(poll, &QTimer::timeout, &app, [=]() mutable {
            if (!(controller->settled() && controller->viewport(0) && elapsed->elapsed() > 1500) && elapsed->elapsed() < 60000) return;
            poll->stop();
            timer->start();
            controller->exportImage(out, mode, w, h, false, true, renderer, samples);
        });
        poll->start(150);
    }

    // ---------------------------------------------------------------- benchmark mode
    if (benchMode) {
        const QString out = cli.value(optBench);
        const int frames = std::max(30, cli.value(optFrames).toInt());
        struct BenchState {
            int phase = 0;      // 0 warm-up, 1 measuring interactive frames, 2 4K offscreen, 3 done
            int counter = 0;
            double firstFrameMs = -1;
            QElapsedTimer frameTimer;
            std::vector<double> intervals, offscreen, gpu, scales;
            QElapsedTimer capTimer;
        };
        auto* st = new BenchState;
        QObject::connect(window, &QQuickWindow::frameSwapped, &app, [=]() {
            if (st->firstFrameMs < 0) st->firstFrameMs = double(g_startTimer.elapsed());
            ViewportItem* vp = controller->viewport(0);
            if (!vp || st->phase > 1) return;
            if (st->phase == 0) return;   // warm-up is driven by the timer below until the scene settles
            st->intervals.push_back(st->frameTimer.nsecsElapsed() / 1e6);
            st->frameTimer.restart();
            if (vp->gpuMs() > 0) st->gpu.push_back(vp->gpuMs());
            st->scales.push_back(vp->renderScale());
            if (++st->counter >= frames) {
                st->phase = 2;
                vp->setNavigating(false);
                st->counter = 0;
                // 4K offscreen frames (single sample each, no accumulation)
                st->capTimer.start();
                vp->captureCurrent(3840, 2160, 1, false);
                return;
            }
            vp->orbitStep(0.4, 0.0);
        });
        QObject::connect(controller, &AppController::snapshotChanged, &app, [] {});
        auto connectCaptures = [=, &app]() {
            ViewportItem* vp = controller->viewport(0);
            if (!vp) return false;
            QObject::connect(vp, &ViewportItem::captureReady, &app, [=, &app](int, const QImage&) {
                if (st->phase != 2) return;
                st->offscreen.push_back(st->capTimer.nsecsElapsed() / 1e6);
                if (++st->counter < 20) {
                    st->capTimer.restart();
                    vp->orbitStep(1.0, 0.0);
                    vp->captureCurrent(3840, 2160, 1, false);
                    return;
                }
                st->phase = 3;
                // picking latency
                std::vector<double> picks;
                QRandomGenerator rng(7);
                for (int i = 0; i < 500; ++i) {
                    QElapsedTimer t;
                    t.start();
                    vp->pickAt(rng.bounded(int(vp->width())), rng.bounded(int(vp->height())));
                    picks.push_back(t.nsecsElapsed() / 1e6);
                }
                SnapshotPtr snap = controller->snapshot();
                QJsonObject o;
                o["backend"] = backend;
                o["scene"] = controller->documentTitle();
                o["atoms"] = qint64(snap ? snap->atomCount : 0);
                o["bonds"] = qint64(snap ? snap->bondCount : 0);
                o["windowLogical"] = QStringLiteral("%1x%2").arg(window->width()).arg(window->height());
                o["devicePixelRatio"] = window->effectiveDevicePixelRatio();
                o["viewportPixels"] = QStringLiteral("%1x%2").arg(int(vp->width() * window->effectiveDevicePixelRatio())).arg(int(vp->height() * window->effectiveDevicePixelRatio()));
                o["swapInterval"] = 0;
                auto stats = [](const std::vector<double>& v) {
                    double sum = 0;
                    for (double x : v) sum += x;
                    QJsonObject s;
                    s["count"] = int(v.size());
                    s["meanMs"] = v.empty() ? 0 : sum / v.size();
                    s["p50Ms"] = percentile(v, 0.50);
                    s["p95Ms"] = percentile(v, 0.95);
                    s["p99Ms"] = percentile(v, 0.99);
                    s["fpsMean"] = v.empty() || sum <= 0 ? 0 : 1000.0 * v.size() / sum;
                    s["fpsP95"] = percentile(v, 0.95) > 0 ? 1000.0 / percentile(v, 0.95) : 0;
                    return s;
                };
                o["interactiveFrames"] = stats(st->intervals);
                o["gpuFrameTime"] = stats(st->gpu);   // GPU time of the whole window frame (timestamps)
                o["navigate"] = navigateBench;
                {
                    double sum = 0, mn = 1;
                    for (double s : st->scales) { sum += s; mn = std::min(mn, s); }
                    QJsonObject rs;
                    rs["mean"] = st->scales.empty() ? 1.0 : sum / st->scales.size();
                    rs["min"] = mn;
                    rs["last"] = st->scales.empty() ? 1.0 : st->scales.back();
                    o["renderScale"] = rs;
                }
                o["offscreen4KFrames"] = stats(st->offscreen);
                o["picking"] = stats(picks);
                o["startupToFirstFrameMs"] = st->firstFrameMs;
                {
                    const QVariantMap g = controller->graphics();
                    QJsonObject gj;
                    for (const char* k : {"gpuName", "driver", "tier", "msaa", "shadowMap", "ssaoSamples", "accumFrames", "renderDevice", "backend"})
                        gj[QLatin1String(k)] = QJsonValue::fromVariant(g.value(QLatin1String(k)));
                    o["graphics"] = gj;
                }
                o["workingSetMB"] = workingSetMB(false);
                o["peakWorkingSetMB"] = workingSetMB(true);
                QFile f(out);
                QDir().mkpath(QFileInfo(out).absolutePath());
                if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(o).toJson());
                fprintf(stderr, "benchmark written to %s\n", qPrintable(out));
                app.exit(0);
            });
            return true;
        };
        QTimer::singleShot(500, &app, [=, &app] {
            if (!connectCaptures()) { fprintf(stderr, "benchmark: no viewport\n"); app.exit(4); return; }
            // Warm-up: wait for the snapshot, thumbnails and refinement to finish (an idle viewport
            // stops presenting, so poll instead of counting frames), then orbit every frame.
            auto* warm = new QTimer(&app);
            QObject::connect(warm, &QTimer::timeout, &app, [=]() {
                ViewportItem* vp = controller->viewport(0);
                if (!vp || !controller->settled() || ++st->counter < 5) return;
                warm->stop();
                st->phase = 1;
                st->counter = 0;
                if (navigateBench) vp->setNavigating(true);
                st->frameTimer.start();
                vp->orbitStep(0.4, 0.0);
            });
            warm->start(100);
        });
        QTimer::singleShot(10 * 60 * 1000, &app, [&app] { fprintf(stderr, "benchmark timeout\n"); app.exit(5); });
    }

    if (!automation) {
        controller->startSession(!cli.isSet(optNoRecovery));
        // Update check (Preferences > Updates). Not in automation modes, so tests make no network requests.
        Updater* updater = controller->updater();
        updater->startAutomaticChecks();
        // Once a frame is on screen: tell a waiting update installer that this version started.
        QObject::connect(window, &QQuickWindow::frameSwapped, updater, [updater] {
            QTimer::singleShot(1000, updater, [updater] { updater->startupMaintenance(); });
        }, Qt::SingleShotConnection);
    }
    const int rc = app.exec();
    engine.clearComponentCache();
    return rc;
}
