// CUDA path tracer: the shared kernel (PtKernel.h) run one thread per pixel, with accumulation,
// adaptive sampling and à-trous denoising on the device.
#include <cuda_runtime.h>
#include "PtCuda.h"
#include <string>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>

namespace forma {
namespace ptcuda {

using namespace pt;

bool compiledIn() { return true; }

static std::string cudaVersionString(int v) { return std::to_string(v / 1000) + "." + std::to_string((v % 1000) / 10); }

const DeviceInfo& device(uint64_t preferredLuid) {
    static DeviceInfo info;
    static std::once_flag once;
    std::call_once(once, [preferredLuid] {
        cudaDriverGetVersion(&info.driverVersion);
        cudaRuntimeGetVersion(&info.runtimeVersion);
        int n = 0;
        const cudaError_t e = cudaGetDeviceCount(&n);
        if (e != cudaSuccess || n == 0) {
            if (e == cudaErrorInsufficientDriver)
                info.reason = info.driverVersion > 0
                    ? "The NVIDIA driver supports CUDA " + cudaVersionString(info.driverVersion) + "; this build needs CUDA " +
                          cudaVersionString(info.runtimeVersion) + ". Update the display driver."
                    : std::string("No NVIDIA display driver with CUDA support is installed.");
            else if (e == cudaErrorNoDevice || n == 0)
                info.reason = "No CUDA-capable NVIDIA GPU was found.";
            else
                info.reason = cudaGetErrorString(e);
            cudaGetLastError();
            return;
        }
        int best = -1;
        long long bestScore = -1;
        std::string skipped;
        for (int i = 0; i < n; ++i) {
            cudaDeviceProp p{};
            if (cudaGetDeviceProperties(&p, i) != cudaSuccess) continue;
            if (p.major * 10 + p.minor < 75) { skipped += (skipped.empty() ? "" : ", ") + std::string(p.name); continue; }   // this build targets Turing and newer
            int computeMode = 0;
            if (cudaDeviceGetAttribute(&computeMode, cudaDevAttrComputeMode, i) == cudaSuccess && computeMode == cudaComputeModeProhibited) continue;
            uint32_t lo = 0, hi = 0;
            std::memcpy(&lo, p.luid, 4);
            std::memcpy(&hi, p.luid + 4, 4);
            const uint64_t luid = (uint64_t(hi) << 32) | lo;
            long long score = (long long)p.multiProcessorCount * 1000 + p.major * 10 + p.minor;
            if (preferredLuid && luid == preferredLuid) score += 1LL << 40;
            if (score > bestScore) {
                bestScore = score;
                best = i;
                info.name = p.name;
                info.ccMajor = p.major;
                info.ccMinor = p.minor;
                info.multiprocessors = p.multiProcessorCount;
                info.memory = p.totalGlobalMem;
                info.luid = luid;
            }
        }
        if (best < 0) {
            info.reason = skipped.empty() ? std::string("No usable CUDA device.")
                                          : skipped + " predates Turing (compute capability 7.5), which this build requires.";
            return;
        }
        info.ordinal = best;
        info.available = true;
    });
    return info;
}

uint64_t bytesPerPixel() {
    // sum 12, alpha 4, lum 4 + 4, count 4, active 1, guides: normal 12, albedo 12, depth 4,
    // resolve: two colour buffers 24 and alpha 4
    return 12 + 4 + 8 + 4 + 1 + 12 + 12 + 4 + 24 + 4;
}

// ---------------------------------------------------------------------------------- kernels
struct Accum {
    V3* sum;
    float* alphaSum;
    float* lumSum;
    float* lumSq;
    int* count;
    uint8_t* active;
    V3* aovN;
    V3* aovA;
    float* aovD;   // overlay depth (translucent sheets skipped)
};

__global__ void passKernel(Scene S, Accum A, int pass, int y0, int y1, int adaptive, unsigned* activeCount) {
    const int x = blockIdx.x * blockDim.x + threadIdx.x;
    const int y = y0 + blockIdx.y * blockDim.y + threadIdx.y;
    bool still = false;
    if (x < S.w && y < y1) {
        const size_t i = size_t(y) * S.w + x;
        if (A.active[i]) {
            const Sample s = pixelSample(S, x, y, pass);
            A.sum[i] += s.color;
            A.alphaSum[i] += s.alpha;
            const float l = lum(s.color);
            A.lumSum[i] += l;
            A.lumSq[i] += l * l;
            const int c = ++A.count[i];
            if (c == 1) {
                const Guide g = pixelGuide(S, x, y);
                A.aovN[i] = g.normal;
                A.aovA[i] = g.albedo;
                A.aovD[i] = g.depth;
            }
            if (adaptive && c >= 32 && (c & 7) == 0 && converged(A.lumSum[i], A.lumSq[i], c)) A.active[i] = 0;
            still = A.active[i] != 0;
        }
    }
    // warp-aggregated count of pixels that still need samples
    const unsigned mask = __ballot_sync(0xffffffffu, still);
    const unsigned lane = (threadIdx.y * blockDim.x + threadIdx.x) & 31u;
    if (lane == 0 && mask) atomicAdd(activeCount, unsigned(__popc(mask)));
}

__global__ void meanKernel(Accum A, size_t n, V3* color, float* alpha) {
    const size_t i = size_t(blockIdx.x) * blockDim.x + threadIdx.x;
    if (i >= n) return;
    const int c = A.count[i];
    color[i] = c ? A.sum[i] / float(c) : V3{};
    alpha[i] = c ? A.alphaSum[i] / float(c) : 0.0f;
}

__global__ void atrousKernel(const V3* cur, V3* next, Accum A, int w, int h, int step, float sigmaL) {
    const int x = blockIdx.x * blockDim.x + threadIdx.x;
    const int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= w || y >= h) return;
    next[size_t(y) * w + x] = atrousPixel(cur, A.aovN, A.aovA, A.aovD, w, h, x, y, step, sigmaL);
}

// ---------------------------------------------------------------------------------- tracer
namespace {

struct DevMem {
    void* p = nullptr;
    DevMem() = default;
    DevMem(const DevMem&) = delete;
    DevMem& operator=(const DevMem&) = delete;
    ~DevMem() { if (p) cudaFree(p); }
    template <typename T> T* as() const { return static_cast<T*>(p); }
};

class CudaTracer final : public Tracer {
public:
    bool init(const HostScene& hs, std::string* error) {
        const DeviceInfo& dev = device();
        if (!dev.available) { *error = dev.reason; return false; }
        m_ordinal = dev.ordinal;
        if (!check(cudaSetDevice(m_ordinal), "select device")) { *error = m_error; return false; }
        if (!check(cudaStreamCreateWithFlags(&m_stream, cudaStreamNonBlocking), "create stream")) { *error = m_error; return false; }
        m_scene = hs.view;
        m_w = hs.view.w;
        m_h = hs.view.h;
        const size_t n = size_t(m_w) * m_h;
        // scene arrays
        auto upload = [&](DevMem& m, const void* src, size_t bytes) -> bool {
            if (!bytes) return true;
            return check(cudaMalloc(&m.p, bytes), "allocate scene") && check(cudaMemcpy(m.p, src, bytes, cudaMemcpyHostToDevice), "upload scene");
        };
        bool ok = upload(m_mats, hs.view.mats, hs.mats * sizeof(Material)) && upload(m_spheres, hs.view.spheres, hs.spheres * sizeof(SphereP)) &&
                  upload(m_cyls, hs.view.cyls, hs.cyls * sizeof(CylP)) && upload(m_tris, hs.view.tris, hs.tris * sizeof(TriP)) &&
                  upload(m_prims, hs.view.prims, hs.prims * sizeof(Prim)) && upload(m_nodes, hs.view.nodes, hs.nodes * sizeof(BvhNode)) &&
                  upload(m_vol, hs.view.vol, hs.volumeFloats * sizeof(float));
        if (!ok) { *error = m_error; return false; }
        m_scene.mats = m_mats.as<Material>();
        m_scene.spheres = m_spheres.as<SphereP>();
        m_scene.cyls = m_cyls.as<CylP>();
        m_scene.tris = m_tris.as<TriP>();
        m_scene.prims = m_prims.as<Prim>();
        m_scene.nodes = m_nodes.as<BvhNode>();
        m_scene.vol = hs.volumeFloats ? m_vol.as<float>() : nullptr;
        // accumulation
        auto alloc = [&](DevMem& m, size_t bytes, int fill) -> bool {
            return check(cudaMalloc(&m.p, bytes), "allocate image buffers") && check(cudaMemsetAsync(m.p, fill, bytes, m_stream), "clear image buffers");
        };
        ok = alloc(m_sum, n * sizeof(V3), 0) && alloc(m_alphaSum, n * 4, 0) && alloc(m_lumSum, n * 4, 0) && alloc(m_lumSq, n * 4, 0) &&
             alloc(m_count, n * 4, 0) && alloc(m_active, n, 1) && alloc(m_aovN, n * sizeof(V3), 0) && alloc(m_aovA, n * sizeof(V3), 0) &&
             alloc(m_aovD, n * 4, 0) && alloc(m_counter, sizeof(unsigned), 0);
        if (!ok) { *error = m_error; return false; }
        m_acc = {m_sum.as<V3>(), m_alphaSum.as<float>(), m_lumSum.as<float>(), m_lumSq.as<float>(), m_count.as<int>(),
                 m_active.as<uint8_t>(), m_aovN.as<V3>(), m_aovA.as<V3>(), m_aovD.as<float>()};
        // start with launches of about one megapixel; adapted to ~25 ms each afterwards
        m_rows = std::clamp((1 << 20) / std::max(1, m_w), 8, std::max(8, m_h));
        if (!check(cudaStreamSynchronize(m_stream), "initialize")) { *error = m_error; return false; }
        return true;
    }

    ~CudaTracer() override {
        if (m_stream) {
            cudaStreamSynchronize(m_stream);
            cudaStreamDestroy(m_stream);
        }
    }

    bool pass(int passIndex, bool adaptive, const std::atomic<bool>* cancel, int* activePixels) override {
        if (!m_error.empty()) return false;
        cudaSetDevice(m_ordinal);
        if (!check(cudaMemsetAsync(m_counter.p, 0, sizeof(unsigned), m_stream), "reset counter")) return false;
        const dim3 block(16, 8);
        // Short launches keep the desktop and FORMA's own UI responsive while the GPU traces,
        // and stay far below the Windows GPU watchdog (TDR) limit.
        for (int y0 = 0; y0 < m_h;) {
            if (cancel && cancel->load()) return false;
            const int y1 = std::min(m_h, y0 + m_rows);
            const dim3 grid((m_w + block.x - 1) / block.x, (y1 - y0 + block.y - 1) / block.y);
            const auto t0 = std::chrono::steady_clock::now();
            passKernel<<<grid, block, 0, m_stream>>>(m_scene, m_acc, passIndex, y0, y1, adaptive ? 1 : 0, m_counter.as<unsigned>());
            if (!check(cudaGetLastError(), "launch") || !check(cudaStreamSynchronize(m_stream), "trace")) return false;
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            const int rows = y1 - y0;
            if (ms > 0.05) m_rows = std::clamp(int(rows * std::clamp(25.0 / ms, 0.5, 2.0)), 8, std::max(8, m_h));
            y0 = y1;
        }
        unsigned active = 0;
        if (!check(cudaMemcpy(&active, m_counter.p, sizeof(unsigned), cudaMemcpyDeviceToHost), "read counter")) return false;
        if (activePixels) *activePixels = int(active);
        return true;
    }

    bool resolve(bool denoise, int passes, std::vector<V3>& color, std::vector<float>& alpha, std::vector<float>& depth) override {
        if (!m_error.empty()) return false;
        cudaSetDevice(m_ordinal);
        const size_t n = size_t(m_w) * m_h;
        if (!m_img0.p && !(check(cudaMalloc(&m_img0.p, n * sizeof(V3)), "allocate resolve buffers") &&
                           check(cudaMalloc(&m_img1.p, n * sizeof(V3)), "allocate resolve buffers") &&
                           check(cudaMalloc(&m_alpha.p, n * 4), "allocate resolve buffers")))
            return false;
        meanKernel<<<unsigned((n + 255) / 256), 256, 0, m_stream>>>(m_acc, n, m_img0.as<V3>(), m_alpha.as<float>());
        V3* cur = m_img0.as<V3>();
        V3* next = m_img1.as<V3>();
        if (denoise && passes >= 2) {
            const dim3 block(16, 8), grid((m_w + 15) / 16, (m_h + 7) / 8);
            const float sigmaL = 0.6f / sqrtf(float(std::max(1, passes)));
            for (int level = 0; level < 5; ++level) {
                atrousKernel<<<grid, block, 0, m_stream>>>(cur, next, m_acc, m_w, m_h, 1 << level, sigmaL);
                std::swap(cur, next);
            }
        }
        if (!check(cudaGetLastError(), "resolve")) return false;
        color.resize(n);
        alpha.resize(n);
        depth.resize(n);
        return check(cudaMemcpyAsync(color.data(), cur, n * sizeof(V3), cudaMemcpyDeviceToHost, m_stream), "read image") &&
               check(cudaMemcpyAsync(alpha.data(), m_alpha.p, n * 4, cudaMemcpyDeviceToHost, m_stream), "read image") &&
               check(cudaMemcpyAsync(depth.data(), m_aovD.p, n * 4, cudaMemcpyDeviceToHost, m_stream), "read image") &&
               check(cudaStreamSynchronize(m_stream), "read image");
    }

    std::string error() const override { return m_error; }

private:
    bool check(cudaError_t e, const char* what) {
        if (e == cudaSuccess) return true;
        if (m_error.empty()) m_error = std::string("CUDA ") + what + " failed: " + cudaGetErrorString(e);
        cudaGetLastError();
        return false;
    }

    int m_ordinal = 0;
    cudaStream_t m_stream = nullptr;
    Scene m_scene;
    int m_w = 0, m_h = 0, m_rows = 64;
    DevMem m_mats, m_spheres, m_cyls, m_tris, m_prims, m_nodes, m_vol;
    DevMem m_sum, m_alphaSum, m_lumSum, m_lumSq, m_count, m_active, m_aovN, m_aovA, m_aovD, m_counter;
    DevMem m_img0, m_img1, m_alpha;
    Accum m_acc{};
    std::string m_error;
};

} // namespace

std::unique_ptr<Tracer> createTracer(const HostScene& scene, std::string* error) {
    auto t = std::make_unique<CudaTracer>();
    std::string err;
    if (!t->init(scene, &err)) {
        if (error) *error = err;
        return nullptr;
    }
    return t;
}

} // namespace ptcuda
} // namespace forma
