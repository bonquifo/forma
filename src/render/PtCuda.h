// CUDA path tracer (NVIDIA GPUs). Pure C++ interface: callers never see CUDA headers.
//
// The CUDA runtime is linked statically and talks to the NVIDIA driver (nvcuda.dll, installed
// with every NVIDIA display driver), so the installed application needs no CUDA toolkit. On a
// system without an NVIDIA driver, or when FORMA is built without the toolkit, available() is
// false and the CPU path tracer is used.
#pragma once
#include "PtKernel.h"
#include <string>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace forma {
namespace ptcuda {

struct DeviceInfo {
    bool available = false;
    int ordinal = -1;
    std::string name;
    int ccMajor = 0, ccMinor = 0;
    int multiprocessors = 0;
    uint64_t memory = 0;          // bytes
    uint64_t luid = 0;            // matches DXGI's (HighPart << 32) | LowPart
    int runtimeVersion = 0, driverVersion = 0;
    std::string reason;               // why CUDA is unavailable
};

/// Probe once (thread-safe). Prefers the device whose LUID equals `preferredLuid` (the adapter
/// FORMA renders on); otherwise the device with the most multiprocessors.
const DeviceInfo& device(uint64_t preferredLuid = 0);
/// True when this build contains the CUDA path tracer at all.
bool compiledIn();

/// Host-side description of the scene arrays a pt::Scene points into.
struct HostScene {
    pt::Scene view;               // pointers refer to host memory
    size_t mats = 0, spheres = 0, cyls = 0, tris = 0, prims = 0, nodes = 0;
    size_t volumeFloats = 0;      // view.vol holds volN³ floats
};

/// Bytes of device memory a w×h path trace needs besides the scene (estimate).
uint64_t bytesPerPixel();

class Tracer {
public:
    virtual ~Tracer() = default;
    /// One sample per still-active pixel. Returns false when cancelled or on a device error.
    virtual bool pass(int passIndex, bool adaptive, const std::atomic<bool>* cancel, int* activePixels) = 0;
    /// Mean colour (optionally à-trous denoised on the device), mean alpha and overlay depth.
    virtual bool resolve(bool denoise, int passes, std::vector<pt::V3>& color, std::vector<float>& alpha, std::vector<float>& depth) = 0;
    virtual std::string error() const = 0;
};

/// Upload the scene and allocate the accumulation buffers. Returns null (with `error`) on failure.
std::unique_ptr<Tracer> createTracer(const HostScene& scene, std::string* error);

} // namespace ptcuda
} // namespace forma
