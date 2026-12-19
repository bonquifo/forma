#include "PathTracer.h"
#include "PtCuda.h"
#include "PtKernel.h"
#include "core/Elements.h"
#include <QThread>
#include <QMetaObject>
#include <QtConcurrent/QtConcurrentMap>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

namespace forma {

namespace {

using pt::V3;
using pt::dot3;
using pt::len3;
using pt::cross3;
using pt::vmin3;
using pt::vmax3;
using pt::lum;

inline V3 toV3(const Vec3& v) { return {float(v.x), float(v.y), float(v.z)}; }
inline float srgbToLin(float s) { return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f); }
inline float linToSrgb(float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f; }
inline V3 hexLin(uint32_t rgb) { return {srgbToLin(((rgb >> 16) & 255) / 255.f), srgbToLin(((rgb >> 8) & 255) / 255.f), srgbToLin((rgb & 255) / 255.f)}; }
inline V3 packedLin(uint32_t rgba) { return {srgbToLin((rgba & 255) / 255.f), srgbToLin(((rgba >> 8) & 255) / 255.f), srgbToLin(((rgba >> 16) & 255) / 255.f)}; }
inline float packedAlpha(uint32_t rgba) { return ((rgba >> 24) & 255) / 255.f; }
inline V3 aces(V3 x) {
    auto f = [](float v) { return std::clamp((v * (2.51f * v + 0.03f)) / (v * (2.43f * v + 0.59f) + 0.14f), 0.0f, 1.0f); };
    return {f(x.x), f(x.y), f(x.z)};
}
constexpr float kPiF = pt::kPi;

} // namespace

// =============================================================================== implementation
struct PathTracer::Impl {
    SnapshotPtr snap;
    Camera cam;
    QSize size;
    PathTraceSettings set;
    Vec3 O;
    pt::Scene S;                       // flat scene view shared with the CUDA tracer

    std::vector<pt::Material> mats;
    std::vector<pt::SphereP> spheres;
    std::vector<pt::CylP> cyls;
    std::vector<pt::TriP> tris;
    std::vector<pt::Prim> prims;
    std::vector<pt::BvhNode> nodes;
    std::shared_ptr<const OrbitalVolume> vol;
    bool hlOn = false;
    V3 hlN, hlColor;
    float hlD = 0, hlTol = 0.4f;

    // device
    std::unique_ptr<ptcuda::Tracer> cuda;
    QString deviceLabel;

    // CPU accumulation
    int w = 0, h = 0;
    std::vector<V3> sum;
    std::vector<float> lumSum, lumSq;
    std::vector<int> count;
    std::vector<uint8_t> active;
    std::vector<V3> aovNormal, aovAlbedo;
    std::vector<float> aovDepth, alphaSum;
    int passes = 0;
    std::atomic<int> activeCount{0};

    // ---------------------------------------------------------------- setup
    void build() {
        const SceneSnapshot& Sn = *snap;
        O = Sn.origin;
        S.eyeRel = toV3(cam.eye() - O);
        S.camF = toV3(cam.forward());
        S.camR = toV3(cam.right());
        S.camU = toV3(cam.up());
        S.ortho = cam.orthographic;
        S.tanHalf = float(std::tan(cam.fovY * 0.5 * kDeg));
        S.orthoH = float(cam.orthoHalfHeight());
        S.aspect = float(double(size.width()) / std::max(1, size.height()));
        S.sceneR = float(std::max(1.0, Sn.sceneRadius));
        S.preset = int(Sn.render.background);
        static const uint32_t tops[3] = {0x2B2F36, 0xDCDEE2, 0x0E1222}, bottoms[3] = {0x141619, 0xB9BCC2, 0x05070E};
        S.bgTop = hexLin(tops[S.preset]);
        S.bgBottom = hexLin(bottoms[S.preset]);
        if (S.preset == 0) { S.envTop = {0.080f, 0.088f, 0.104f}; S.envHor = {0.034f, 0.038f, 0.046f}; S.envBot = {0.012f, 0.013f, 0.016f}; }
        else if (S.preset == 1) { S.envTop = {0.86f, 0.87f, 0.89f}; S.envHor = {0.50f, 0.51f, 0.54f}; S.envBot = {0.20f, 0.205f, 0.215f}; }
        else { S.envTop = {0.020f, 0.026f, 0.060f}; S.envHor = {0.010f, 0.013f, 0.030f}; S.envBot = {0.003f, 0.004f, 0.008f}; }
        S.clipOn = Sn.clipEnabled;
        S.clipN = toV3(Sn.clipNormal);
        S.clipD = float(Sn.clipD - dot(Sn.clipNormal, O));
        hlOn = Sn.highlightEnabled;
        hlN = toV3(Sn.highlightNormal);
        hlD = float(Sn.highlightD - dot(Sn.highlightNormal, O));
        hlTol = float(Sn.highlightTol);
        hlColor = hexLin(Sn.highlightColor);
        S.groundOn = Sn.showGround;
        S.shadowsOn = Sn.shadows;
        S.groundZ = float(Sn.groundZ - O.z);
        S.maxBounces = std::clamp(set.maxBounces, 1, 16);
        S.transparent = set.transparent;

        // light rig: same construction as the raster renderer (key follows the camera yaw)
        Vec3 f = cam.forward(), r = cam.right();
        Vec3 rh = normalize(Vec3{r.x, r.y, 0}), bh = normalize(Vec3{-f.x, -f.y, 0});
        if (length2(rh) < 1e-9) rh = {1, 0, 0};
        if (length2(bh) < 1e-9) bh = {0, -1, 0};
        Vec3 L = normalize(rh * -0.55 + bh * 0.32 + Vec3{0, 0, 1.0});
        Vec3 side = normalize(cross(Vec3{0, 0, 1}, L));
        Vec3 fill = normalize(L * -0.6 + side * 0.9 + Vec3{0, 0, 0.35});
        Vec3 top = normalize(Vec3{0, 0, 1} - L * 0.15);
        const float soft = float(std::clamp(set.softness, 0.0, 1.0));
        const float I = float(set.intensity);
        V3 tint = S.preset == 2 ? V3{0.62f, 0.70f, 1.0f} : V3{1.0f, 0.985f, 0.96f};
        float lift = S.preset == 2 ? 0.55f : S.preset == 1 ? 1.25f : 1.0f;
        auto addLight = [&](const Vec3& axis, float halfAngle, float irradiance) {
            float cm = std::cos(halfAngle);
            float omega = 2 * kPiF * (1 - cm);
            S.lights[S.lightCount++] = {toV3(axis), cm, tint * (irradiance * lift * I / omega), irradiance};
        };
        addLight(L, 0.10f + 0.40f * soft, 2.9f);
        addLight(fill, 0.30f + 0.35f * soft, 0.55f);
        addLight(top, 0.45f + 0.30f * soft, 0.65f);

        auto addMat = [&](const pt::Material& m) { mats.push_back(m); return uint32_t(mats.size() - 1); };
        for (const SphereInstance& si : Sn.spheres) {
            pt::Material m;
            m.albedo = packedLin(si.color);
            m.opacity = packedAlpha(si.color);
            m.rough = std::max(0.04f, ((si.flags >> 16) & 255) / 255.f);
            m.metal = ((si.flags >> 24) & 255) / 255.f;
            m.clip = (si.flags & kFlagNoClip) ? 0u : 1u;
            V3 c{si.x, si.y, si.z};
            if (hlOn && (si.flags & kFlagPlaneHighlight) && std::abs(dot3(hlN, c) - hlD) <= hlTol) {
                m.albedo = hlColor;
                m.metal *= 0.4f;
            }
            spheres.push_back({c, si.r, addMat(m), si.flags});
            prims.push_back({pt::PSphere, uint32_t(spheres.size() - 1)});
        }
        for (const TubeInstance& ti : Sn.tubes) {
            pt::Material ma, mb;
            ma.albedo = packedLin(ti.colorA);
            mb.albedo = packedLin(ti.colorB);
            ma.rough = mb.rough = std::max(0.04f, ((ti.flags >> 16) & 255) / 255.f);
            ma.metal = mb.metal = ((ti.flags >> 24) & 255) / 255.f;
            ma.clip = mb.clip = (ti.flags & kFlagNoClip) ? 0u : 1u;
            uint32_t a = addMat(ma), b = addMat(mb);
            cyls.push_back({{ti.ax, ti.ay, ti.az}, {ti.bx, ti.by, ti.bz}, ti.r, a, b});
            prims.push_back({pt::PCylinder, uint32_t(cyls.size() - 1)});
        }
        for (const MeshDraw& md : Sn.meshes) {
            if (!md.mesh) continue;
            pt::Material m;
            m.albedo = hexLin(md.color);
            m.opacity = float(md.transparent ? md.opacity : 1.0);
            m.rough = float(std::max(0.04, md.roughness));
            m.metal = float(md.metallic);
            m.emissive = float(md.emissive);
            m.clip = md.clip ? 1u : 0u;
            uint32_t mi = addMat(m);
            const Mesh& mesh = *md.mesh;
            const float sc = float(md.scale);
            const V3 tr = toV3(md.translate - O);
            auto P = [&](uint32_t i) { return V3{mesh.positions[3 * i], mesh.positions[3 * i + 1], mesh.positions[3 * i + 2]} * sc + tr; };
            auto N = [&](uint32_t i) {
                return mesh.normals.size() == mesh.positions.size() ? V3{mesh.normals[3 * i], mesh.normals[3 * i + 1], mesh.normals[3 * i + 2]} : V3{0, 0, 1};
            };
            for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
                uint32_t i0 = mesh.indices[t], i1 = mesh.indices[t + 1], i2 = mesh.indices[t + 2];
                pt::TriP tri{P(i0), P(i1), P(i2), N(i0), N(i1), N(i2), mi};
                if (len3(cross3(tri.v1 - tri.v0, tri.v2 - tri.v0)) < 1e-12f) continue;
                tris.push_back(tri);
                prims.push_back({pt::PTriangle, uint32_t(tris.size() - 1)});
            }
        }
        if (Sn.volume && Sn.volume->volume && Sn.volume->volume->grid.n >= 2) {
            vol = Sn.volume->volume;
            S.vol = vol->normalized.data();
            S.volN = vol->grid.n;
            S.volC = toV3(Vec3{0, 0, 0} - O);
            S.volH = float(vol->halfAngstrom);
            S.volInvSpan = 1.0f / (2 * S.volH);
            double maxAbs = std::max(1e-12, double(vol->grid.maxAbs));
            S.volIso = float(Sn.volume->iso / maxAbs);
            S.volOpacity = float(Sn.volume->opacity);
            S.volSigma = float(5.5 / S.volH) * S.volOpacity;
            S.volPos = hexLin(Sn.volume->positive);
            S.volNeg = hexLin(Sn.volume->negative);
            S.volSlice = Sn.volume->slice;
            S.sliceN = toV3(Sn.volume->sliceNormal);
            S.sliceD = float(Sn.volume->sliceOffset - dot(Sn.volume->sliceNormal, O));
        }
        buildBvh();
        S.mats = mats.data();
        S.spheres = spheres.data();
        S.cyls = cyls.data();
        S.tris = tris.data();
        S.prims = prims.data();
        S.nodes = nodes.data();
        S.nodeCount = uint32_t(nodes.size());
    }

    void primBounds(const pt::Prim& p, V3& lo, V3& hi) const {
        switch (p.type) {
        case pt::PSphere: { const pt::SphereP& s = spheres[p.index]; lo = s.c - V3{s.r, s.r, s.r}; hi = s.c + V3{s.r, s.r, s.r}; break; }
        case pt::PCylinder: { const pt::CylP& c = cyls[p.index]; lo = vmin3(c.a, c.b) - V3{c.r, c.r, c.r}; hi = vmax3(c.a, c.b) + V3{c.r, c.r, c.r}; break; }
        default: { const pt::TriP& t = tris[p.index]; lo = vmin3(vmin3(t.v0, t.v1), t.v2); hi = vmax3(vmax3(t.v0, t.v1), t.v2); break; }
        }
    }

    void buildBvh() {
        nodes.clear();
        if (prims.empty()) return;
        std::vector<V3> lo(prims.size()), hi(prims.size()), cen(prims.size());
        for (size_t i = 0; i < prims.size(); ++i) {
            primBounds(prims[i], lo[i], hi[i]);
            cen[i] = (lo[i] + hi[i]) * 0.5f;
        }
        std::vector<uint32_t> idx(prims.size());
        std::iota(idx.begin(), idx.end(), 0u);
        nodes.reserve(prims.size() * 2);
        struct Task { uint32_t node, first, count; };
        nodes.push_back({});
        std::vector<Task> stack{{0, 0, uint32_t(prims.size())}};
        while (!stack.empty()) {
            Task t = stack.back();
            stack.pop_back();
            V3 blo{1e30f, 1e30f, 1e30f}, bhi{-1e30f, -1e30f, -1e30f}, clo = blo, chi = bhi;
            for (uint32_t i = t.first; i < t.first + t.count; ++i) {
                blo = vmin3(blo, lo[idx[i]]); bhi = vmax3(bhi, hi[idx[i]]);
                clo = vmin3(clo, cen[idx[i]]); chi = vmax3(chi, cen[idx[i]]);
            }
            nodes[t.node].lo = blo;
            nodes[t.node].hi = bhi;
            if (t.count <= 4) { nodes[t.node].first = t.first; nodes[t.node].count = t.count; continue; }
            V3 ext = chi - clo;
            int axis = ext.x > ext.y ? (ext.x > ext.z ? 0 : 2) : (ext.y > ext.z ? 1 : 2);
            float split;
            // binned SAH (12 bins)
            constexpr int B = 12;
            float cmin = clo[axis], cext = ext[axis];
            if (cext < 1e-9f) { split = cmin; }
            else {
                struct Bin { V3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f}; int n = 0; } bins[B];
                for (uint32_t i = t.first; i < t.first + t.count; ++i) {
                    int b = std::min(B - 1, int((cen[idx[i]][axis] - cmin) / cext * B));
                    bins[b].n++;
                    bins[b].lo = vmin3(bins[b].lo, lo[idx[i]]);
                    bins[b].hi = vmax3(bins[b].hi, hi[idx[i]]);
                }
                auto area = [](const V3& l, const V3& h) { V3 d = h - l; return d.x < 0 ? 0.f : 2 * (d.x * d.y + d.y * d.z + d.z * d.x); };
                float best = 1e30f;
                int bestB = B / 2;
                for (int s = 1; s < B; ++s) {
                    V3 l0{1e30f, 1e30f, 1e30f}, h0{-1e30f, -1e30f, -1e30f}, l1 = l0, h1 = h0;
                    int n0 = 0, n1 = 0;
                    for (int b = 0; b < s; ++b) if (bins[b].n) { l0 = vmin3(l0, bins[b].lo); h0 = vmax3(h0, bins[b].hi); n0 += bins[b].n; }
                    for (int b = s; b < B; ++b) if (bins[b].n) { l1 = vmin3(l1, bins[b].lo); h1 = vmax3(h1, bins[b].hi); n1 += bins[b].n; }
                    if (!n0 || !n1) continue;
                    float c = area(l0, h0) * n0 + area(l1, h1) * n1;
                    if (c < best) { best = c; bestB = s; }
                }
                split = cmin + cext * bestB / B;
            }
            auto mid = std::partition(idx.begin() + t.first, idx.begin() + t.first + t.count, [&](uint32_t i) { return cen[i][axis] < split; });
            uint32_t nl = uint32_t(mid - (idx.begin() + t.first));
            if (nl == 0 || nl == t.count) {
                nl = t.count / 2;
                std::nth_element(idx.begin() + t.first, idx.begin() + t.first + nl, idx.begin() + t.first + t.count,
                                 [&](uint32_t a, uint32_t b) { return cen[a][axis] < cen[b][axis]; });
            }
            uint32_t left = uint32_t(nodes.size());
            nodes.push_back({});
            nodes.push_back({});
            nodes[t.node].left = left;
            nodes[t.node].count = 0;
            stack.push_back({left, t.first, nl});
            stack.push_back({left + 1, t.first + nl, t.count - nl});
        }
        std::vector<pt::Prim> sorted(prims.size());
        for (size_t i = 0; i < idx.size(); ++i) sorted[i] = prims[idx[i]];
        prims.swap(sorted);
    }

    // ---------------------------------------------------------------- devices
    void initCpu() {
        cuda.reset();
        const size_t n = size_t(w) * h;
        sum.assign(n, V3{});
        lumSum.assign(n, 0);
        lumSq.assign(n, 0);
        count.assign(n, 0);
        active.assign(n, 1);
        aovNormal.assign(n, V3{});
        aovAlbedo.assign(n, V3{});
        aovDepth.assign(n, 0);
        alphaSum.assign(n, 0);
        activeCount = int(n);
        passes = 0;
        deviceLabel = QStringLiteral("CPU \u00B7 %1 threads").arg(QThread::idealThreadCount());
    }

    void init() {
        w = size.width();
        h = size.height();
        S.w = w;
        S.h = h;
        passes = 0;
        activeCount = w * h;
        if (snap && set.useGpu && ptcuda::device().available) {
            const ptcuda::DeviceInfo& dev = ptcuda::device();
            const double need = double(ptcuda::bytesPerPixel()) * w * h +
                                double(mats.size() * sizeof(pt::Material) + spheres.size() * sizeof(pt::SphereP) + cyls.size() * sizeof(pt::CylP) +
                                       tris.size() * sizeof(pt::TriP) + prims.size() * sizeof(pt::Prim) + nodes.size() * sizeof(pt::BvhNode) +
                                       (vol ? vol->normalized.size() * sizeof(float) : 0));
            if (need < double(dev.memory) * 0.6) {
                ptcuda::HostScene hs;
                hs.view = S;
                hs.mats = mats.size();
                hs.spheres = spheres.size();
                hs.cyls = cyls.size();
                hs.tris = tris.size();
                hs.prims = prims.size();
                hs.nodes = nodes.size();
                hs.volumeFloats = vol ? size_t(S.volN) * S.volN * S.volN : 0;
                std::string err;
                cuda = ptcuda::createTracer(hs, &err);
                if (cuda) deviceLabel = QStringLiteral("CUDA \u00B7 %1").arg(QString::fromStdString(dev.name));
                else qWarning("FORMA: CUDA path tracer unavailable (%s); tracing on the CPU", err.c_str());
            } else {
                qWarning("FORMA: a %dx%d path trace needs %.1f GB on the GPU; tracing on the CPU", w, h, need / 1e9);
            }
        }
        if (!cuda) initCpu();
    }

    // ---------------------------------------------------------------- passes
    bool runPass(const std::atomic<bool>* cancel) {
        if (activeCount.load() == 0 || passes >= set.samples) return false;
        const int pass = passes;
        if (cuda) {
            int stillActive = 0;
            if (cuda->pass(pass, set.adaptive, cancel, &stillActive)) {
                ++passes;
                activeCount = stillActive;
                return stillActive > 0 && passes < set.samples;
            }
            if (cancel && cancel->load()) return false;
            // device error (lost device, out of memory, driver reset): continue on the CPU from scratch
            qWarning("FORMA: %s; continuing on the CPU", cuda->error().c_str());
            initCpu();
            return true;
        }
        std::vector<int> rows(h);
        std::iota(rows.begin(), rows.end(), 0);
        std::atomic<int> stillActive{0};
        QtConcurrent::blockingMap(rows, [&](int y) {
            if (cancel && cancel->load()) return;
            int local = 0;
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * w + x;
                if (!active[i]) continue;
                const pt::Sample s = pt::pixelSample(S, x, y, pass);
                sum[i] += s.color;
                alphaSum[i] += s.alpha;
                float l = lum(s.color);
                lumSum[i] += l;
                lumSq[i] += l * l;
                int c = ++count[i];
                if (c == 1) {
                    const pt::Guide g = pt::pixelGuide(S, x, y);
                    aovNormal[i] = g.normal;
                    aovAlbedo[i] = g.albedo;
                    aovDepth[i] = g.depth;
                }
                if (set.adaptive && c >= 32 && (c & 7) == 0 && pt::converged(lumSum[i], lumSq[i], c)) active[i] = 0;
                if (active[i]) ++local;
            }
            stillActive += local;
        });
        if (cancel && cancel->load()) return false;
        ++passes;
        activeCount = stillActive.load();
        return activeCount.load() > 0 && passes < set.samples;
    }

    // ---------------------------------------------------------------- output
    /// Mean colour (denoised when enabled), mean alpha and the overlay depth on the host.
    void resolve(std::vector<V3>& m, std::vector<float>& alpha, std::vector<float>& depth) const {
        const bool dn = set.denoise && passes >= 2;
        if (cuda && cuda->resolve(dn, passes, m, alpha, depth)) return;
        const size_t n = sum.size();
        m.resize(n);
        alpha.resize(n);
        for (size_t i = 0; i < n; ++i) {
            m[i] = count[i] ? sum[i] / float(count[i]) : V3{};
            alpha[i] = count[i] ? alphaSum[i] / count[i] : 0.0f;
        }
        depth = aovDepth;
        if (!dn || n == 0) return;
        // edge-avoiding à-trous wavelet filter (5 levels) guided by normal, depth and albedo
        std::vector<V3> next(n);
        const float sigmaL = 0.6f / std::sqrt(float(std::max(1, passes)));
        std::vector<int> rows(h);
        std::iota(rows.begin(), rows.end(), 0);
        for (int level = 0; level < 5; ++level) {
            const int step = 1 << level;
            QtConcurrent::blockingMap(rows, [&](int y) {
                for (int x = 0; x < w; ++x)
                    next[size_t(y) * w + x] = pt::atrousPixel(m.data(), aovNormal.data(), aovAlbedo.data(), aovDepth.data(), w, h, x, y, step, sigmaL);
            });
            m.swap(next);
        }
    }

    void compositeOverlays(std::vector<V3>& img, std::vector<float>& alpha, const std::vector<float>& depthBuf) const {
        const SceneSnapshot& Sn = *snap;
        auto project = [&](const V3& p, float& sx, float& sy, float& depth) -> bool {
            V3 rel = p - S.eyeRel;
            float vx = dot3(rel, S.camR), vy = dot3(rel, S.camU), vz = dot3(rel, S.camF);
            float nx, ny;
            if (S.ortho) { nx = vx / (S.orthoH * S.aspect); ny = vy / S.orthoH; depth = vz + S.sceneR * 4.0f; }
            else {
                if (vz <= 1e-4f) return false;
                nx = vx / (vz * S.tanHalf * S.aspect);
                ny = vy / (vz * S.tanHalf);
                depth = len3(rel);
            }
            sx = (nx * 0.5f + 0.5f) * w;
            sy = (0.5f - ny * 0.5f) * h;
            return true;
        };
        const float scale = std::max(1.0f, h / 1000.0f);
        auto blend = [&](int x, int y, const V3& c, float a) {
            if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
            size_t i = size_t(y) * w + x;
            img[i] = img[i] * (1 - a) + c * a;
            alpha[i] = alpha[i] + (1 - alpha[i]) * a;
        };
        // lines (depth tested; hidden segments faint, like the raster hidden-line pass)
        for (const LineInstance& l : Sn.lines) {
            if (l.flags & kLineHiddenPass) continue;
            V3 a{l.ax, l.ay, l.az}, b{l.bx, l.by, l.bz};
            float ax, ay, ad, bx, by, bd;
            if (!project(a, ax, ay, ad) || !project(b, bx, by, bd)) continue;
            V3 col = packedLin(l.color);
            float baseA = packedAlpha(l.color);
            float len = std::hypot(bx - ax, by - ay);
            int n = std::max(1, int(len * 1.5f));
            float width = std::max(1.0f, l.width * scale);
            float dashLen = l.dash * scale, gapLen = l.gap * scale;
            for (int k = 0; k <= n; ++k) {
                float t = float(k) / n;
                if (dashLen > 0 && gapLen > 0 && std::fmod(t * len, dashLen + gapLen) > dashLen) continue;
                float x = ax + (bx - ax) * t, y = ay + (by - ay) * t, dep = ad + (bd - ad) * t;
                int cx = int(x), cy = int(y);
                if (cx < 0 || cy < 0 || cx >= w || cy >= h) continue;
                float sceneDepth = depthBuf[size_t(cy) * w + cx];
                bool hidden = (l.flags & kLineDepthTest) && sceneDepth > 0 && dep > sceneDepth * 1.002f + 0.02f;
                float aMul = hidden ? 0.22f : 1.0f;
                int rad = int(std::ceil(width * 0.5f));
                for (int oy = -rad; oy <= rad; ++oy)
                    for (int ox = -rad; ox <= rad; ++ox) {
                        float dd = std::hypot(cx + 0.5f + ox - x, cy + 0.5f + oy - y);
                        float cov = std::clamp(width * 0.5f + 0.5f - dd, 0.0f, 1.0f);
                        blend(cx + ox, cy + oy, col, cov * baseA * aMul * 0.35f);
                    }
            }
        }
        // probability points (additive, depth tested)
        for (const PointInstance& ptI : Sn.points) {
            float sx, sy, dep;
            if (!project({ptI.x, ptI.y, ptI.z}, sx, sy, dep)) continue;
            int x = int(sx), y = int(sy);
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            size_t i = size_t(y) * w + x;
            if (depthBuf[i] > 0 && dep > depthBuf[i]) continue;
            V3 c = packedLin(ptI.color);
            float a = packedAlpha(ptI.color) * 0.5f;
            img[i] += c * a;
            alpha[i] = std::min(1.0f, alpha[i] + a);
        }
    }

    QImage toImage(bool final) const {
        std::vector<V3> m;
        std::vector<float> alpha, depthBuf;
        resolve(m, alpha, depthBuf);
        if (m.size() != size_t(w) * h) return {};
        if (!set.transparent) std::fill(alpha.begin(), alpha.end(), 1.0f);
        compositeOverlays(m, alpha, depthBuf);
        QImage img(w, h, set.transparent ? QImage::Format_RGBA8888_Premultiplied : QImage::Format_RGB32);
        const float ex = float(set.exposure);
        pt::Rng rng(1234);
        for (int y = 0; y < h; ++y) {
            if (set.transparent) {
                uchar* line = img.scanLine(y);
                for (int x = 0; x < w; ++x) {
                    size_t i = size_t(y) * w + x;
                    V3 c = aces(m[i] * ex);
                    float a = std::clamp(alpha[i], 0.0f, 1.0f);
                    line[4 * x + 0] = uchar(std::clamp(linToSrgb(c.x) * a * 255.f + 0.5f, 0.f, 255.f));
                    line[4 * x + 1] = uchar(std::clamp(linToSrgb(c.y) * a * 255.f + 0.5f, 0.f, 255.f));
                    line[4 * x + 2] = uchar(std::clamp(linToSrgb(c.z) * a * 255.f + 0.5f, 0.f, 255.f));
                    line[4 * x + 3] = uchar(std::clamp(a * 255.f + 0.5f, 0.f, 255.f));
                }
            } else {
                QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    V3 c = aces(m[size_t(y) * w + x] * ex);
                    float dith = final ? (rng.uniform() - 0.5f) : 0.0f;
                    line[x] = qRgb(int(std::clamp(linToSrgb(c.x) * 255.f + 0.5f + dith, 0.f, 255.f)), int(std::clamp(linToSrgb(c.y) * 255.f + 0.5f + dith, 0.f, 255.f)),
                                   int(std::clamp(linToSrgb(c.z) * 255.f + 0.5f + dith, 0.f, 255.f)));
                }
            }
        }
        return img;
    }
};

PathTracer::PathTracer(SnapshotPtr snap, const Camera& cam, QSize size, const PathTraceSettings& s) : d(std::make_unique<Impl>()) {
    d->snap = std::move(snap);
    d->cam = cam;
    d->size = size.expandedTo(QSize(1, 1));
    d->set = s;
    if (d->snap) d->build();
    d->init();
}

PathTracer::~PathTracer() = default;
bool PathTracer::pass(const std::atomic<bool>* cancel) { return d->snap ? d->runPass(cancel) : false; }
int PathTracer::samples() const { return d->passes; }
int PathTracer::activePixels() const { return d->activeCount.load(); }
QImage PathTracer::image(bool final) const { return d->toImage(final); }
QString PathTracer::device() const { return d->deviceLabel; }
bool PathTracer::onGpu() const { return d->cuda != nullptr; }

QImage renderPathTracedStill(SnapshotPtr snap, const Camera& cam, QSize size, const PathTraceSettings& s, const std::atomic<bool>* cancel,
                             const std::function<void(double)>& progress, QString* device) {
    PathTracer pt(std::move(snap), cam, size, s);
    if (device) *device = pt.device();
    while (pt.pass(cancel)) {
        if (progress) progress(double(pt.samples()) / std::max(1, s.samples));
        if (cancel && cancel->load()) return {};
    }
    if (cancel && cancel->load()) return {};
    if (progress) progress(1.0);
    return pt.image(true);
}

// =============================================================================== provider
static PathTraceImageProvider* g_ptProvider = nullptr;
PathTraceImageProvider* PathTraceImageProvider::instance() {
    if (!g_ptProvider) g_ptProvider = new PathTraceImageProvider();
    return g_ptProvider;
}
void PathTraceImageProvider::put(const QImage& img) {
    QMutexLocker lock(&m_mutex);
    m_image = img;
}
QImage PathTraceImageProvider::requestImage(const QString&, QSize* size, const QSize&) {
    QMutexLocker lock(&m_mutex);
    if (size) *size = m_image.size();
    return m_image.isNull() ? QImage(1, 1, QImage::Format_ARGB32_Premultiplied) : m_image;
}

// =============================================================================== runner
PathTraceRunner::PathTraceRunner() = default;
PathTraceRunner::~PathTraceRunner() { stop(); }

void PathTraceRunner::stop() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
    m_cancel = false;
    m_running = false;
}

void PathTraceRunner::start(SnapshotPtr snap, const Camera& cam, QSize size, const PathTraceSettings& s) {
    stop();
    if (!snap || size.isEmpty()) return;
    m_running = true;
    const int gen = ++m_generation;
    m_thread = std::thread([this, snap, cam, size, s, gen] {
        PathTracer pt(snap, cam, size, s);
        auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        bool more = true;
        while (more && !m_cancel.load()) {
            more = pt.pass(&m_cancel);
            if (m_cancel.load()) break;
            auto now = std::chrono::steady_clock::now();
            // publish at most ~6 frames per second, always the first and the last
            if (!more || pt.samples() <= 2 || now - last > std::chrono::milliseconds(160)) {
                last = now;
                QImage img = pt.image(!more);
                PathTraceImageProvider::instance()->put(img);
                const int samples = pt.samples();
                const QString url = QStringLiteral("image://pathtrace/%1-%2").arg(gen).arg(++m_frame);
                const QString device = pt.device();
                QMetaObject::invokeMethod(this, [this, samples, s, url, gen, device] {
                    if (gen == m_generation.load()) emit progress(samples, s.samples, url, device);
                }, Qt::QueuedConnection);
            }
        }
        m_running = false;
    });
}

} // namespace forma
