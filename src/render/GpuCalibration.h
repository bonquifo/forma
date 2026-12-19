// GPU calibration: the quality tier from a measurement instead of specifications.
//
// Integrated graphics and non-NVIDIA GPUs expose no vendor-neutral shader-core count or clock, so
// FORMA renders its own reference frames on them: the silicon lattice (impostor atoms and bonds,
// shadows, SSAO) and the 3d orbital (volume ray march), at 1920×1080 with each tier's interactive
// settings, lowest tier first. The chosen tier is the highest whose heavier reference frame fits
// that tier's frame budget. Results are cached per GPU, driver version and graphics backend.
#pragma once
#include "GpuInfo.h"
#include <QByteArray>
#include <QString>
#include <algorithm>
#include <vector>

class QOffscreenSurface;

namespace forma {

struct TierCost {
    GpuTier tier = GpuTier::Minimal;
    double siliconMs = 0;     // one interactive 1920×1080 frame of the silicon lattice
    double orbitalMs = 0;     // one interactive 1920×1080 frame of the 3d orbital
    double costMs() const { return std::max(siliconMs, orbitalMs); }
};

struct GpuCalibration {
    bool valid = false;
    QString key;              // calibrationKey() the measurement belongs to
    QString device;           // what the measurement actually rendered on (QRhi driver info)
    QString backend, driver, measuredAt;
    bool gpuTimestamps = false;   // frame times from GPU timestamps (otherwise wall clock)
    std::vector<TierCost> costs;  // lowest tier first; stops after the first tier over its budget
    GpuTier tier = GpuTier::Minimal;
    double elapsedMs = 0;
    QString error;

    QString reason() const;
    /// GPU time of one interactive 1920×1080 reference frame at tier `t`: measured, or for tiers
    /// above the highest measured one extrapolated at 1.5× per tier (each tier measured here
    /// cost 1.5× the one below). -1 when nothing was measured.
    double frameCostMs(GpuTier t) const;
    QByteArray toJson() const;
    static GpuCalibration fromJson(const QByteArray& json);
};

/// Interactive frame budget at 1920×1080 a tier must meet to be chosen: Low 60 fps at 1080p,
/// Medium 60 fps at 1440p, High 60 fps at 4K, Ultra 120 fps at 4K (pixel-scaled to 1080p).
/// Minimal has no budget: it is the floor.
double tierBudgetMs(GpuTier t);
/// The highest measured tier within its budget (Minimal when none is).
GpuTier tierFromCosts(const std::vector<TierCost>& costs);
/// Largest raster capture, in pixels, whose single accumulated sample takes at most
/// `maxSampleMs` of GPU time, given `frameMs`, the GPU time of one interactive 1920×1080 frame.
/// Each sample is one GPU submission, and Windows resets a GPU that stays busy for about 2 s;
/// stills (finer orbital grids, more SSAO) cost about 2.1× the interactive frame.
qint64 timedCapturePixels(double frameMs, double maxSampleMs = 1000.0);
/// Cache key: the adapter, its driver version and the backend (bumped when the reference changes).
QString calibrationKey(const GpuAdapter& a, const QString& backend);

/// Render the reference frames on adapter `a` with a private offscreen QRhi. `backend`: "vulkan",
/// "d3d12", "d3d11" or "opengl" (OpenGL needs `glSurface`, created on the GUI thread, and only
/// measures when the driver actually renders on `a`). Thread-agnostic; one to two seconds on
/// entry-level integrated graphics, less on faster GPUs.
GpuCalibration calibrateGpu(const GpuAdapter& a, const QString& backend, QOffscreenSurface* glSurface = nullptr);

} // namespace forma
