// GPU inventory, performance tiers and the render profile derived from them.
//
// Adapters are enumerated with DXGI (every vendor, LUID, memory, driver version) and DXCore
// (integrated or discrete). NVIDIA adapters are enriched through NVML, which ships with the
// NVIDIA driver (compute capability, CUDA core count, maximum graphics clock), and are tiered
// from those specifications. GPUs without such data (integrated graphics, other vendors) are
// tiered by measurement instead: see GpuCalibration.h. No SDK is needed at run time.
#pragma once
#include <QString>
#include <cstdint>
#include <vector>

namespace forma {

enum class GpuTier { Minimal = 0, Low = 1, Medium = 2, High = 3, Ultra = 4 };

struct GpuAdapter {
    QString name;
    uint32_t vendorId = 0, deviceId = 0;
    uint64_t luid = 0;                    // DXGI adapter LUID: (HighPart << 32) | LowPart
    uint64_t dedicatedVideoMemory = 0;    // bytes (for integrated GPUs: the firmware carve-out)
    uint64_t sharedSystemMemory = 0;      // bytes of system memory the GPU may also use
    bool software = false;                // WARP / Basic Render Driver
    bool integrated = false;              // shares system memory with the CPU (DXCore IsIntegrated, or D3D12 UMA)
    QString driverVersion;                // user-mode driver version from DXGI, e.g. "32.0.21025.1004"
    int dxgiIndex = -1;                   // IDXGIFactory1::EnumAdapters1 order (Qt's QT_D3D_ADAPTER_INDEX)
    // NVIDIA details from NVML (valid when nvml == true)
    bool nvml = false;
    int ccMajor = 0, ccMinor = 0;         // CUDA compute capability
    int cudaCores = 0;                    // FP32 lanes
    int maxGraphicsClockMHz = 0;
    uint64_t nvmlMemory = 0;              // bytes, as NVML reports it
    QString pciBusId;
    bool laptop = false;

    bool isNvidia() const { return vendorId == 0x10DE; }
    QString vendorName() const;
    QString architecture() const;         // "Blackwell", "Ada Lovelace", … (NVIDIA only)
    double fp32Tflops() const;            // cores × 2 FLOP × max clock; 0 when unknown
    uint64_t videoMemory() const { return nvmlMemory ? nvmlMemory : dedicatedVideoMemory; }
    /// Stable identity across launches (LUIDs change on reboot): "10de:2b85:NVIDIA GeForce RTX 5090".
    QString key() const;
};

/// Memory FORMA budgets render targets and captures against. Discrete GPUs: their video memory.
/// Integrated GPUs: the carve-out plus the shared system memory Windows lets the GPU use, at most
/// half of physical memory (the CPU needs the rest). `physicalMemory` 0 means unknown.
uint64_t renderMemoryBudget(const GpuAdapter& a, uint64_t physicalMemory);
uint64_t physicalMemoryBytes();

struct GpuClass {
    GpuTier tier = GpuTier::High;
    bool tuned = false;                   // tier derived from specifications or a measurement
    bool measurable = false;              // no specifications: FORMA measures this GPU (GpuCalibration)
    QString reason;                       // human-readable basis of the decision
};

/// Pure classification of one adapter from its specifications (unit-tested with known GPUs).
/// Integrated and non-NVIDIA GPUs get a provisional tier and `measurable`; the measured tier replaces it.
GpuClass classifyGpu(const GpuAdapter& a);

/// Windows' per-app graphics preference (Settings ▸ System ▸ Display ▸ Graphics), parsed from the
/// "GpuPreference=N;" value Windows stores: 0 let Windows decide, 1 power saving, 2 high performance.
int parseGpuPreference(const QString& value);

struct GpuInventory {
    std::vector<GpuAdapter> adapters;     // hardware adapters first, in DXGI order; WARP last
    QString nvidiaDriver;                 // e.g. "621.47" (empty without NVML)
    int powerSaving = -1;                 // first hardware adapter in Windows' minimum-power order
    int windowsPreference = 0;            // parseGpuPreference() of this executable's Windows setting
    uint64_t physicalMemory = 0;          // bytes of system RAM
    int preferred = -1;                   // adapter FORMA renders on
    QString preferredSource;              // "automatic", "windows", "settings" or "command line"
};

/// The adapter to render on: a forced index (--gpu, FORMA_GPU) wins, then the adapter saved in
/// Preferences (GpuAdapter::key), then Windows' per-app preference, then FORMA's own choice
/// (a discrete NVIDIA GPU first, then the highest tier, then the most memory; software last).
struct AdapterChoice { int index = -1; QString source; };
AdapterChoice chooseAdapter(const GpuInventory& inv, int forcedIndex, const QString& savedKey);

/// Enumerate once and cache; the first call decides the adapter (see chooseAdapter).
const GpuInventory& gpuInventory(int forcedIndex = -1, const QString& savedKey = {});
/// Index of the adapter a renderer reports through QRhi::driverInfo(), or -1.
int matchAdapter(const GpuInventory& inv, uint32_t vendorId, uint32_t deviceId, const QString& name);

QString tierName(GpuTier t);              // "ultra", "high", "medium", "low", "minimal"
QString tierLabel(GpuTier t);             // "Ultra", "High", …
bool tierFromName(const QString& s, GpuTier* out);
constexpr GpuTier kAllTiers[] = {GpuTier::Minimal, GpuTier::Low, GpuTier::Medium, GpuTier::High, GpuTier::Ultra};

/// Everything the renderer, the snapshot builder and the path tracer scale with the GPU tier.
struct RenderProfile {
    GpuTier tier = GpuTier::High;
    int msaa = 4;                         // requested sample count (clamped to what the GPU supports)
    int shadowMapSize = 2048;
    int ssaoSamples = 16;
    int accumFrames = 48;                 // progressive raster refinement at rest
    int volumeSteps[3] = {110, 200, 320}; // ray-march steps: draft (moving) / interactive / still
    int orbitalGrid[2] = {192, 256};      // volume grid cap: interactive / still capture
    double stillGridScale = 1.5;          // still exports sample the orbital this much finer than the document grid
    int isoGrid = 160;                    // isosurface extraction grid cap
    int grainPoints[2] = {90000, 160000}; // probability grain in the volumetric view
    int cloudPoints[2] = {200000, 400000};// point-cloud representation
    double minRenderScale = 0.5;          // dynamic resolution floor while navigating
    int maxTargetHz = 120;                // dynamic resolution aims for min(display refresh, this), at least 60
    int ptBounces = 3;                    // path tracer maximum bounces
    uint64_t videoMemory = 0;             // bytes the renderer may budget (renderMemoryBudget; 0 = unknown)
};
RenderProfile profileForTier(GpuTier t);

/// Process-wide active profile: written on the GUI thread, read by render threads and the
/// snapshot builder. The default is the "High" profile (FORMA's standard settings).
void setActiveRenderProfile(const RenderProfile& p);
RenderProfile activeRenderProfile();
int activeRenderProfileGeneration();       // increments on every change

/// What the renderer actually runs on, as reported by QRhi after initialization.
struct RenderDevice {
    bool valid = false;
    QString backend;                       // "Vulkan", "D3D12", …
    QString name;                          // QRhiDriverInfo::deviceName
    uint32_t vendorId = 0, deviceId = 0;
    bool software = false;
    int textureSizeMax = 0;
    int maxSampleCount = 1;
    bool timestamps = false;
};
void reportRenderDevice(const RenderDevice& d);
RenderDevice renderDevice();

/// Bytes of GPU memory the renderer's targets take per pixel at `msaa` samples (estimate).
double renderTargetBytesPerPixel(int msaa, bool offscreen);
/// Largest offscreen raster capture: texture limit and a share of video memory.
/// `videoMemory` 0 means unknown (assume 4 GB).
int maxCaptureDimension(int textureSizeMax, uint64_t videoMemory);
/// Sample count for an offscreen capture of `size` that fits the memory budget (accumulated
/// jittered frames already anti-alias, so large captures can drop MSAA without visible loss).
int captureSampleCount(int wanted, qint64 pixels, uint64_t videoMemory);

/// Machine-readable summary (for --gpu-info, the About box and test reports).
QString gpuInventoryJson(const GpuInventory& inv);

} // namespace forma
