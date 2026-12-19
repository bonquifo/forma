// Stand-in for builds without the CUDA toolkit: the path tracer runs on the CPU.
#include "PtCuda.h"

namespace forma {
namespace ptcuda {

bool compiledIn() { return false; }

const DeviceInfo& device(uint64_t) {
    static const DeviceInfo info = [] {
        DeviceInfo i;
        i.reason = "This build of FORMA was compiled without the CUDA path tracer.";
        return i;
    }();
    return info;
}

uint64_t bytesPerPixel() { return 89; }

std::unique_ptr<Tracer> createTracer(const HostScene&, std::string* error) {
    if (error) *error = device().reason;
    return nullptr;
}

} // namespace ptcuda
} // namespace forma
