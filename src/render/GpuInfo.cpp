#include "GpuInfo.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <tuple>

#ifdef Q_OS_WIN
#include <windows.h>
#include <d3d12.h>
#include <dxcore_interface.h>
#include <dxgi1_6.h>
#endif

namespace forma {

// ============================================================================ adapter facts
QString GpuAdapter::vendorName() const {
    switch (vendorId) {
    case 0x10DE: return QStringLiteral("NVIDIA");
    case 0x1002: case 0x1022: return QStringLiteral("AMD");
    case 0x8086: return QStringLiteral("Intel");
    case 0x1414: return QStringLiteral("Microsoft");
    case 0x5143: return QStringLiteral("Qualcomm");
    default: return QStringLiteral("0x%1").arg(vendorId, 4, 16, QLatin1Char('0'));
    }
}

QString GpuAdapter::architecture() const {
    if (!isNvidia() || ccMajor == 0) return {};
    const int cc = ccMajor * 10 + ccMinor;
    if (ccMajor >= 10) return QStringLiteral("Blackwell");
    if (cc >= 90) return QStringLiteral("Hopper");
    if (cc == 89) return QStringLiteral("Ada Lovelace");
    if (cc >= 80) return QStringLiteral("Ampere");
    if (cc == 75) return QStringLiteral("Turing");
    if (cc >= 70) return QStringLiteral("Volta");
    if (cc >= 60) return QStringLiteral("Pascal");
    if (cc >= 50) return QStringLiteral("Maxwell");
    return QStringLiteral("Kepler or older");
}

double GpuAdapter::fp32Tflops() const {
    if (cudaCores <= 0) return 0;
    const int mhz = maxGraphicsClockMHz > 0 ? maxGraphicsClockMHz : 1800;
    return double(cudaCores) * 2.0 * mhz / 1e6;
}

QString GpuAdapter::key() const {
    return QStringLiteral("%1:%2:%3").arg(vendorId, 4, 16, QLatin1Char('0')).arg(deviceId, 4, 16, QLatin1Char('0')).arg(name.trimmed());
}

uint64_t renderMemoryBudget(const GpuAdapter& a, uint64_t physicalMemory) {
    if (!a.integrated || a.nvmlMemory) return a.videoMemory();
    uint64_t m = a.dedicatedVideoMemory + a.sharedSystemMemory;
    if (physicalMemory) m = std::min(m, physicalMemory / 2);
    return std::max(m, a.dedicatedVideoMemory);
}

uint64_t physicalMemoryBytes() {
#ifdef Q_OS_WIN
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) return ms.ullTotalPhys;
#endif
    return 0;
}

int parseGpuPreference(const QString& value) {
    // e.g. "SwapEffectUpgradeEnable=1;GpuPreference=1;" (order and other keys vary)
    for (const QString& part : value.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq < 0 || part.left(eq).trimmed().compare(QLatin1String("GpuPreference"), Qt::CaseInsensitive) != 0) continue;
        bool ok = false;
        const int v = part.mid(eq + 1).trimmed().toInt(&ok);
        return ok && (v == 1 || v == 2) ? v : 0;
    }
    return 0;
}

// ============================================================================ classification
GpuClass classifyGpu(const GpuAdapter& a) {
    GpuClass c;
    if (a.software) {
        c.tier = GpuTier::Minimal;
        c.tuned = true;
        c.reason = QStringLiteral("Software rasterizer (no GPU acceleration)");
        return c;
    }
    if (!a.isNvidia()) {
        // No vendor-neutral way to read shader cores and clocks: FORMA measures these GPUs
        // (GpuCalibration) and keeps a provisional tier until a measurement exists.
        c.measurable = true;
        c.tuned = false;
        if (a.integrated) {
            c.tier = GpuTier::Low;
            c.reason = QStringLiteral("Integrated GPU (shares system memory), not yet measured");
        } else {
            c.tier = GpuTier::High;
            c.reason = QStringLiteral("Standard settings until FORMA has measured this GPU");
        }
        return c;
    }
    const double gb = double(a.videoMemory()) / double(1ull << 30);
    double tflops = a.fp32Tflops();
    if (a.laptop) tflops *= 0.7;   // sustained clocks on laptops sit well below the reported maximum
    GpuTier t;
    if (a.cudaCores <= 0) {
        t = gb >= 15.5 ? GpuTier::High : gb >= 7.5 ? GpuTier::Medium : GpuTier::Low;
    } else {
        t = tflops >= 55 ? GpuTier::Ultra : tflops >= 30 ? GpuTier::High : tflops >= 12 ? GpuTier::Medium : GpuTier::Low;
    }
    // memory floors (render targets, volume grids and path-tracer buffers scale with them)
    if (t == GpuTier::Ultra && gb < 11.5) t = GpuTier::High;
    if (t == GpuTier::High && gb < 7.5) t = GpuTier::Medium;
    if (t == GpuTier::Medium && gb < 5.5) t = GpuTier::Low;
    // Pascal and older: no CUDA path tracing in this build, older shader throughput
    if (a.ccMajor > 0 && a.ccMajor * 10 + a.ccMinor < 75 && t > GpuTier::Medium) t = GpuTier::Medium;
    c.tier = t;
    c.tuned = true;
    c.measurable = a.cudaCores <= 0;   // no core count: a measurement is more reliable than memory size
    QStringList parts;
    if (!a.architecture().isEmpty()) parts << a.architecture();
    if (a.cudaCores > 0) parts << QStringLiteral("%1 CUDA cores").arg(a.cudaCores);
    if (tflops > 0) parts << QStringLiteral("%1 TFLOPS FP32%2").arg(tflops, 0, 'f', 0).arg(a.laptop ? QStringLiteral(" (laptop)") : QString());
    parts << QStringLiteral("%1 GB").arg(gb, 0, 'f', 0);
    if (a.cudaCores <= 0) parts << QStringLiteral("core count unavailable, tier from memory");
    c.reason = parts.join(QStringLiteral(", "));
    return c;
}

QString tierName(GpuTier t) {
    switch (t) {
    case GpuTier::Ultra: return QStringLiteral("ultra");
    case GpuTier::High: return QStringLiteral("high");
    case GpuTier::Medium: return QStringLiteral("medium");
    case GpuTier::Low: return QStringLiteral("low");
    default: return QStringLiteral("minimal");
    }
}
QString tierLabel(GpuTier t) {
    QString n = tierName(t);
    n[0] = n[0].toUpper();
    return n;
}
bool tierFromName(const QString& s, GpuTier* out) {
    for (GpuTier t : kAllTiers)
        if (s.compare(tierName(t), Qt::CaseInsensitive) == 0) { *out = t; return true; }
    return false;
}

RenderProfile profileForTier(GpuTier t) {
    RenderProfile p;   // defaults are the "High" tier (FORMA's standard settings)
    p.tier = t;
    switch (t) {
    case GpuTier::Ultra:
        p.msaa = 8;
        p.shadowMapSize = 4096;
        p.ssaoSamples = 24;
        p.accumFrames = 64;
        p.volumeSteps[0] = 160; p.volumeSteps[1] = 320; p.volumeSteps[2] = 512;
        p.orbitalGrid[0] = 320; p.orbitalGrid[1] = 448;
        p.stillGridScale = 2.0;
        p.isoGrid = 224;
        p.grainPoints[0] = 160000; p.grainPoints[1] = 320000;
        p.cloudPoints[0] = 400000; p.cloudPoints[1] = 800000;
        p.minRenderScale = 0.6;
        p.ptBounces = 6;
        break;
    case GpuTier::High:
        p.ptBounces = 4;
        break;
    case GpuTier::Medium:
        p.ssaoSamples = 12;
        p.accumFrames = 32;
        p.volumeSteps[0] = 96; p.volumeSteps[1] = 160; p.volumeSteps[2] = 256;
        p.orbitalGrid[0] = 160; p.orbitalGrid[1] = 224;
        p.stillGridScale = 1.25;
        p.isoGrid = 128;
        p.grainPoints[0] = 60000; p.grainPoints[1] = 120000;
        p.cloudPoints[0] = 150000; p.cloudPoints[1] = 300000;
        p.ptBounces = 3;
        break;
    case GpuTier::Low:
        p.msaa = 2;
        p.shadowMapSize = 1024;
        p.ssaoSamples = 8;
        p.accumFrames = 16;
        p.volumeSteps[0] = 64; p.volumeSteps[1] = 128; p.volumeSteps[2] = 200;
        p.orbitalGrid[0] = 128; p.orbitalGrid[1] = 192;
        p.stillGridScale = 1.0;
        p.isoGrid = 112;
        p.grainPoints[0] = 40000; p.grainPoints[1] = 90000;
        p.cloudPoints[0] = 100000; p.cloudPoints[1] = 200000;
        p.minRenderScale = 0.5;
        p.maxTargetHz = 60;
        p.ptBounces = 3;
        break;
    case GpuTier::Minimal:
        // Entry-level integrated graphics and software rendering: no MSAA while moving (the jittered
        // refinement at rest still anti-aliases), short ray marches, coarse orbital grids, and a
        // render scale that may drop further while navigating.
        p.msaa = 1;
        p.shadowMapSize = 1024;
        p.ssaoSamples = 6;
        p.accumFrames = 12;
        p.volumeSteps[0] = 40; p.volumeSteps[1] = 80; p.volumeSteps[2] = 144;
        p.orbitalGrid[0] = 96; p.orbitalGrid[1] = 160;
        p.stillGridScale = 1.0;
        p.isoGrid = 96;
        p.grainPoints[0] = 25000; p.grainPoints[1] = 60000;
        p.cloudPoints[0] = 60000; p.cloudPoints[1] = 150000;
        p.minRenderScale = 0.35;
        p.maxTargetHz = 60;
        p.ptBounces = 3;
        break;
    }
    return p;
}

// ============================================================================ active profile
namespace {
std::mutex g_profileMutex;
RenderProfile g_profile;
std::atomic<int> g_profileGen{0};
std::mutex g_deviceMutex;
RenderDevice g_device;
} // namespace

void setActiveRenderProfile(const RenderProfile& p) {
    {
        std::lock_guard<std::mutex> lock(g_profileMutex);
        g_profile = p;
    }
    ++g_profileGen;
}
RenderProfile activeRenderProfile() {
    std::lock_guard<std::mutex> lock(g_profileMutex);
    return g_profile;
}
int activeRenderProfileGeneration() { return g_profileGen.load(); }

void reportRenderDevice(const RenderDevice& d) {
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    g_device = d;
}
RenderDevice renderDevice() {
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    return g_device;
}

double renderTargetBytesPerPixel(int msaa, bool offscreen) {
    // normal+depth RGBA32F 16, mask 4, prepass depth 4, AO raw + blurred 8, resolved HDR 8,
    // accumulation ping-pong 16, final RGBA8 4 (offscreen); MSAA colour RGBA16F 8/sample and
    // depth-stencil (allocated as 8/sample on some drivers).
    double b = 16 + 4 + 4 + 8 + 8 + 16 + (offscreen ? 4 : 0);
    if (msaa > 1) b += 16.0 * msaa;
    else b += 8;   // single-sample depth
    return b;
}

static uint64_t captureBudget(uint64_t videoMemory) {
    const uint64_t vram = videoMemory ? videoMemory : (4ull << 30);
    // leave room for the interactive viewport, the scene and the rest of the desktop
    return uint64_t(double(vram) * 0.45);
}

int maxCaptureDimension(int textureSizeMax, uint64_t videoMemory) {
    const int texMax = textureSizeMax > 0 ? textureSizeMax : 8192;
    const double px = double(captureBudget(videoMemory)) / renderTargetBytesPerPixel(1, true);
    const int square = int(std::sqrt(std::max(0.0, px)));
    return std::max(16, std::min(texMax, square));
}

int captureSampleCount(int wanted, qint64 pixels, uint64_t videoMemory) {
    const double budget = double(captureBudget(videoMemory));
    int s = std::max(1, wanted);
    while (s > 1 && renderTargetBytesPerPixel(s, true) * double(pixels) > budget) s /= 2;
    return s;
}

// ============================================================================ enumeration
#ifdef Q_OS_WIN
namespace {

// Minimal NVML declarations (nvml.dll ships with every NVIDIA driver; no SDK needed).
typedef int nvmlReturn_t;
typedef struct nvmlDevice_st* nvmlDevice_t;
struct nvmlPciInfo_t {
    char busIdLegacy[16];
    unsigned int domain, bus, device;
    unsigned int pciDeviceId;      // (device id << 16) | vendor id
    unsigned int pciSubSystemId;
    char busId[32];
};
struct nvmlMemory_t { unsigned long long total, free, used; };

struct Nvml {
    HMODULE dll = nullptr;
    nvmlReturn_t (*init)() = nullptr;
    nvmlReturn_t (*shutdown)() = nullptr;
    nvmlReturn_t (*driverVersion)(char*, unsigned int) = nullptr;
    nvmlReturn_t (*count)(unsigned int*) = nullptr;
    nvmlReturn_t (*handle)(unsigned int, nvmlDevice_t*) = nullptr;
    nvmlReturn_t (*name)(nvmlDevice_t, char*, unsigned int) = nullptr;
    nvmlReturn_t (*pci)(nvmlDevice_t, nvmlPciInfo_t*) = nullptr;
    nvmlReturn_t (*memory)(nvmlDevice_t, nvmlMemory_t*) = nullptr;
    nvmlReturn_t (*cc)(nvmlDevice_t, int*, int*) = nullptr;
    nvmlReturn_t (*cores)(nvmlDevice_t, unsigned int*) = nullptr;
    nvmlReturn_t (*maxClock)(nvmlDevice_t, int, unsigned int*) = nullptr;

    bool load() {
        // System32 only: never pick up an nvml.dll from the working or application directory.
        dll = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return false;
        auto sym = [this](const char* n) { return reinterpret_cast<void*>(GetProcAddress(dll, n)); };
        init = reinterpret_cast<decltype(init)>(sym("nvmlInit_v2"));
        shutdown = reinterpret_cast<decltype(shutdown)>(sym("nvmlShutdown"));
        driverVersion = reinterpret_cast<decltype(driverVersion)>(sym("nvmlSystemGetDriverVersion"));
        count = reinterpret_cast<decltype(count)>(sym("nvmlDeviceGetCount_v2"));
        handle = reinterpret_cast<decltype(handle)>(sym("nvmlDeviceGetHandleByIndex_v2"));
        name = reinterpret_cast<decltype(name)>(sym("nvmlDeviceGetName"));
        pci = reinterpret_cast<decltype(pci)>(sym("nvmlDeviceGetPciInfo_v3"));
        memory = reinterpret_cast<decltype(memory)>(sym("nvmlDeviceGetMemoryInfo"));
        cc = reinterpret_cast<decltype(cc)>(sym("nvmlDeviceGetCudaComputeCapability"));
        cores = reinterpret_cast<decltype(cores)>(sym("nvmlDeviceGetNumGpuCores"));
        maxClock = reinterpret_cast<decltype(maxClock)>(sym("nvmlDeviceGetMaxClockInfo"));
        if (!init || !shutdown || !count || !handle || !pci || init() != 0) {
            FreeLibrary(dll);
            dll = nullptr;
            return false;
        }
        return true;
    }
    ~Nvml() {
        if (dll) {
            shutdown();
            FreeLibrary(dll);
        }
    }
};

template <typename T> struct ComPtr {
    T* p = nullptr;
    ~ComPtr() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

uint64_t luidValue(const LUID& l) { return (uint64_t(uint32_t(l.HighPart)) << 32) | uint64_t(l.LowPart); }

int indexOfLuid(const GpuInventory& inv, uint64_t luid) {
    for (size_t i = 0; i < inv.adapters.size(); ++i)
        if (inv.adapters[i].luid == luid) return int(i);
    return -1;
}

// DXCore (Windows 10 2004 and later) states directly whether an adapter is integrated.
// Returns the adapters it could classify; dxcore.dll is loaded from System32 only.
std::vector<bool> integratedFromDxCore(GpuInventory& inv) {
    std::vector<bool> known(inv.adapters.size(), false);
    HMODULE dll = LoadLibraryExW(L"dxcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return known;
    using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
    auto create = reinterpret_cast<CreateFactory>(reinterpret_cast<void*>(GetProcAddress(dll, "DXCoreCreateAdapterFactory")));
    if (create) {
        ComPtr<IDXCoreAdapterFactory> factory;
        ComPtr<IDXCoreAdapterList> list;
        // DXCORE_ADAPTER_ATTRIBUTE_D3D11_GRAPHICS (every adapter that can render)
        static const GUID kD3D11Graphics = {0x8c47866b, 0x7583, 0x450d, {0xf0, 0xf0, 0x6b, 0xad, 0xa8, 0x95, 0xaf, 0x4b}};
        if (SUCCEEDED(create(__uuidof(IDXCoreAdapterFactory), reinterpret_cast<void**>(&factory))) &&
            SUCCEEDED(factory->CreateAdapterList(1, &kD3D11Graphics, __uuidof(IDXCoreAdapterList), reinterpret_cast<void**>(&list)))) {
            for (uint32_t i = 0; i < list->GetAdapterCount(); ++i) {
                ComPtr<IDXCoreAdapter> ad;
                if (FAILED(list->GetAdapter(i, __uuidof(IDXCoreAdapter), reinterpret_cast<void**>(&ad)))) continue;
                LUID luid{};
                bool integrated = false;
                if (FAILED(ad->GetProperty(DXCoreAdapterProperty::InstanceLuid, sizeof(luid), &luid))) continue;
                if (!ad->IsPropertySupported(DXCoreAdapterProperty::IsIntegrated) ||
                    FAILED(ad->GetProperty(DXCoreAdapterProperty::IsIntegrated, sizeof(integrated), &integrated))) continue;
                const int j = indexOfLuid(inv, luidValue(luid));
                if (j < 0 || inv.adapters[size_t(j)].software) continue;
                inv.adapters[size_t(j)].integrated = integrated;
                known[size_t(j)] = true;
            }
        }
    }
    FreeLibrary(dll);
    return known;
}

// Fallback without DXCore: a Direct3D 12 device reports unified memory (UMA) on integrated GPUs.
void integratedFromD3D12(GpuInventory& inv, IDXGIFactory1* factory, const std::vector<bool>& known) {
    HMODULE dll = nullptr;
    for (size_t j = 0; j < inv.adapters.size(); ++j) {
        GpuAdapter& a = inv.adapters[j];
        if (known[j] || a.software || a.dxgiIndex < 0) continue;
        if (!dll && !(dll = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))) return;
        auto create = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(dll, "D3D12CreateDevice")));
        if (!create) break;
        ComPtr<IDXGIAdapter1> ad;
        if (FAILED(factory->EnumAdapters1(UINT(a.dxgiIndex), &ad))) continue;
        ComPtr<ID3D12Device> dev;
        if (FAILED(create(ad.p, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void**>(&dev)))) continue;
        D3D12_FEATURE_DATA_ARCHITECTURE arch{};
        if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &arch, sizeof(arch)))) a.integrated = arch.UMA != FALSE;
    }
    if (dll) FreeLibrary(dll);
}

// Windows' per-app graphics preference for this executable (read only).
int windowsGpuPreference() {
    wchar_t exe[4096] = {};
    const DWORD n = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
    if (n == 0 || n >= std::size(exe)) return 0;
    wchar_t value[512] = {};
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences", exe, RRF_RT_REG_SZ, nullptr, value, &bytes) != ERROR_SUCCESS)
        return 0;
    return parseGpuPreference(QString::fromWCharArray(value));
}

// WARP, and the Microsoft Basic Render Driver that Windows renders with when no GPU driver is
// installed (virtual machines, cloud and CI hosts). DXGI does not flag the latter as software, so it
// is recognized by its IDs, as Microsoft documents and Qt's Direct3D backends do.
bool isSoftwareAdapter(const DXGI_ADAPTER_DESC1& d) {
    return (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 || (d.VendorId == 0x1414 && d.DeviceId == 0x8c);
}

void enumerate(GpuInventory& inv) {
    inv.physicalMemory = physicalMemoryBytes();
    inv.windowsPreference = windowsGpuPreference();
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) return;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> ad;
        if (factory->EnumAdapters1(i, &ad) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_ADAPTER_DESC1 d{};
        if (FAILED(ad->GetDesc1(&d))) continue;
        GpuAdapter a;
        a.name = QString::fromWCharArray(d.Description);
        a.vendorId = d.VendorId;
        a.deviceId = d.DeviceId;
        a.luid = luidValue(d.AdapterLuid);
        a.dedicatedVideoMemory = d.DedicatedVideoMemory;
        a.sharedSystemMemory = d.SharedSystemMemory;
        a.software = isSoftwareAdapter(d);
        a.dxgiIndex = int(i);
        a.laptop = a.name.contains(QLatin1String("Laptop"), Qt::CaseInsensitive) || a.name.contains(QLatin1String("Max-Q"), Qt::CaseInsensitive);
        LARGE_INTEGER umd{};
        if (SUCCEEDED(ad->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd)))
            a.driverVersion = QStringLiteral("%1.%2.%3.%4").arg(HIWORD(umd.HighPart)).arg(LOWORD(umd.HighPart)).arg(HIWORD(umd.LowPart)).arg(LOWORD(umd.LowPart));
        inv.adapters.push_back(a);
    }
    std::stable_partition(inv.adapters.begin(), inv.adapters.end(), [](const GpuAdapter& a) { return !a.software; });

    integratedFromD3D12(inv, factory.p, integratedFromDxCore(inv));

    // Windows' power-saving order (DXGI 1.6): the GPU it would pick for "Power saving"
    ComPtr<IDXGIFactory6> f6;
    if (SUCCEEDED(factory->QueryInterface(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&f6)))) {
        for (UINT i = 0; inv.powerSaving < 0; ++i) {
            ComPtr<IDXGIAdapter1> ad;
            if (FAILED(f6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_MINIMUM_POWER, __uuidof(IDXGIAdapter1), reinterpret_cast<void**>(&ad)))) break;
            DXGI_ADAPTER_DESC1 d{};
            if (FAILED(ad->GetDesc1(&d)) || isSoftwareAdapter(d)) continue;
            inv.powerSaving = indexOfLuid(inv, luidValue(d.AdapterLuid));
        }
    }

    Nvml nv;
    if (!nv.load()) return;
    char buf[96] = {};
    if (nv.driverVersion && nv.driverVersion(buf, sizeof(buf)) == 0) inv.nvidiaDriver = QString::fromLatin1(buf);
    unsigned int n = 0;
    if (nv.count(&n) != 0) return;
    std::vector<bool> used(inv.adapters.size(), false);
    for (unsigned int k = 0; k < n; ++k) {
        nvmlDevice_t dev = nullptr;
        if (nv.handle(k, &dev) != 0) continue;
        nvmlPciInfo_t pi{};
        if (nv.pci(dev, &pi) != 0) continue;
        const uint32_t vendor = pi.pciDeviceId & 0xFFFF, device = pi.pciDeviceId >> 16;
        // pair with the first unpaired DXGI adapter of the same PCI id (identical GPUs pair in order)
        for (size_t j = 0; j < inv.adapters.size(); ++j) {
            GpuAdapter& a = inv.adapters[j];
            if (used[j] || a.vendorId != vendor || a.deviceId != device) continue;
            used[j] = true;
            a.nvml = true;
            a.pciBusId = QString::fromLatin1(pi.busId);
            if (nv.name && nv.name(dev, buf, sizeof(buf)) == 0) a.name = QString::fromLatin1(buf);
            nvmlMemory_t mem{};
            if (nv.memory && nv.memory(dev, &mem) == 0) a.nvmlMemory = mem.total;
            int ma = 0, mi = 0;
            if (nv.cc && nv.cc(dev, &ma, &mi) == 0) { a.ccMajor = ma; a.ccMinor = mi; }
            unsigned int c = 0;
            if (nv.cores && nv.cores(dev, &c) == 0) a.cudaCores = int(c);
            unsigned int clk = 0;
            if (nv.maxClock && nv.maxClock(dev, 0 /* NVML_CLOCK_GRAPHICS */, &clk) == 0) a.maxGraphicsClockMHz = int(clk);
            a.laptop = a.laptop || a.name.contains(QLatin1String("Laptop"), Qt::CaseInsensitive);
            break;
        }
    }
}

} // namespace
#endif

int matchAdapter(const GpuInventory& inv, uint32_t vendorId, uint32_t deviceId, const QString& name) {
    if (vendorId == 0) {
        // OpenGL reports no PCI ids, only GL_RENDERER (e.g. "NVIDIA GeForce RTX 5090/PCIe/SSE2")
        for (size_t i = 0; i < inv.adapters.size(); ++i)
            if (!inv.adapters[i].software && !name.isEmpty() && name.contains(inv.adapters[i].name.trimmed(), Qt::CaseInsensitive)) return int(i);
        return -1;
    }
    int first = -1;
    for (size_t i = 0; i < inv.adapters.size(); ++i) {
        const GpuAdapter& a = inv.adapters[i];
        if (a.vendorId != vendorId || a.deviceId != deviceId) continue;
        if (first < 0) first = int(i);
        if (!name.isEmpty() && name.trimmed().compare(a.name.trimmed(), Qt::CaseInsensitive) == 0) return int(i);
    }
    return first;
}

AdapterChoice chooseAdapter(const GpuInventory& inv, int forcedIndex, const QString& savedKey) {
    const int n = int(inv.adapters.size());
    if (forcedIndex >= 0 && forcedIndex < n) return {forcedIndex, QStringLiteral("command line")};
    if (!savedKey.isEmpty() && savedKey != QLatin1String("auto"))
        for (int i = 0; i < n; ++i)
            if (inv.adapters[size_t(i)].key() == savedKey) return {i, QStringLiteral("settings")};
    if (inv.windowsPreference == 1 && inv.powerSaving >= 0 && inv.powerSaving < n && !inv.adapters[size_t(inv.powerSaving)].software)
        return {inv.powerSaving, QStringLiteral("windows")};
    // Discrete before integrated, NVIDIA first, then the highest tier, then the most memory; software last.
    int best = -1;
    auto rank = [](const GpuAdapter& a) {
        return std::make_tuple(!a.software, !a.integrated, a.isNvidia(), int(classifyGpu(a).tier), a.videoMemory());
    };
    for (int i = 0; i < n; ++i)
        if (best < 0 || rank(inv.adapters[size_t(i)]) > rank(inv.adapters[size_t(best)])) best = i;
    return {best, inv.windowsPreference == 2 ? QStringLiteral("windows") : QStringLiteral("automatic")};
}

const GpuInventory& gpuInventory(int forcedIndex, const QString& savedKey) {
    static GpuInventory inv;
    static std::once_flag once;
    std::call_once(once, [forcedIndex, &savedKey] {
#ifdef Q_OS_WIN
        enumerate(inv);
#endif
        const AdapterChoice c = chooseAdapter(inv, forcedIndex, savedKey);
        inv.preferred = c.index;
        inv.preferredSource = c.source;
    });
    return inv;
}

QString gpuInventoryJson(const GpuInventory& inv) {
    QJsonObject root;
    root[QStringLiteral("nvidiaDriver")] = inv.nvidiaDriver;
    root[QStringLiteral("preferred")] = inv.preferred;
    root[QStringLiteral("preferredSource")] = inv.preferredSource;
    root[QStringLiteral("powerSaving")] = inv.powerSaving;
    root[QStringLiteral("windowsPreference")] = inv.windowsPreference == 1 ? QStringLiteral("power saving")
                                              : inv.windowsPreference == 2 ? QStringLiteral("high performance") : QStringLiteral("let Windows decide");
    root[QStringLiteral("physicalMemoryMB")] = double(inv.physicalMemory >> 20);
    QJsonArray arr;
    for (const GpuAdapter& a : inv.adapters) {
        const GpuClass c = classifyGpu(a);
        QJsonObject o;
        o[QStringLiteral("name")] = a.name;
        o[QStringLiteral("key")] = a.key();
        o[QStringLiteral("vendor")] = a.vendorName();
        o[QStringLiteral("vendorId")] = QStringLiteral("0x%1").arg(a.vendorId, 4, 16, QLatin1Char('0'));
        o[QStringLiteral("deviceId")] = QStringLiteral("0x%1").arg(a.deviceId, 4, 16, QLatin1Char('0'));
        o[QStringLiteral("dxgiIndex")] = a.dxgiIndex;
        o[QStringLiteral("software")] = a.software;
        o[QStringLiteral("integrated")] = a.integrated;
        o[QStringLiteral("driverVersion")] = a.driverVersion;
        o[QStringLiteral("videoMemoryMB")] = double(a.videoMemory() >> 20);
        o[QStringLiteral("sharedMemoryMB")] = double(a.sharedSystemMemory >> 20);
        o[QStringLiteral("memoryBudgetMB")] = double(renderMemoryBudget(a, inv.physicalMemory) >> 20);
        o[QStringLiteral("measurable")] = c.measurable;
        if (a.nvml) {
            o[QStringLiteral("architecture")] = a.architecture();
            o[QStringLiteral("computeCapability")] = QStringLiteral("%1.%2").arg(a.ccMajor).arg(a.ccMinor);
            o[QStringLiteral("cudaCores")] = a.cudaCores;
            o[QStringLiteral("maxGraphicsClockMHz")] = a.maxGraphicsClockMHz;
            o[QStringLiteral("fp32Tflops")] = a.fp32Tflops();
            o[QStringLiteral("pciBusId")] = a.pciBusId;
            o[QStringLiteral("laptop")] = a.laptop;
        }
        o[QStringLiteral("tier")] = tierName(c.tier);
        o[QStringLiteral("tuned")] = c.tuned;
        o[QStringLiteral("reason")] = c.reason;
        arr.append(o);
    }
    root[QStringLiteral("adapters")] = arr;
    return QString::fromUtf8(QJsonDocument(root).toJson());
}

} // namespace forma
