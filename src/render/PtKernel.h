// Path-tracing kernel shared by the CPU path tracer (PathTracer.cpp) and the CUDA path tracer
// (PtCuda.cu). Everything here is plain data and inline functions that compile both as host C++
// and as CUDA device code, so both devices trace exactly the same light transport: same scene
// layout, same BVH, same materials, same per-pixel random sequences.
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__CUDACC__)
#define PT_HD __host__ __device__ inline
#else
#define PT_HD inline
#endif

namespace forma {
namespace pt {

constexpr float kPi = 3.14159265358979f;

// min/max with std::min/std::max semantics. (MSVC compiles fminf/fmaxf as library calls, which made
// the BVH slab test several times slower on the CPU; these become single min/max instructions.)
PT_HD float minf(float a, float b) { return b < a ? b : a; }
PT_HD float maxf(float a, float b) { return a < b ? b : a; }

// Precision policy for the CUDA build (measured against the CPU on the sample scenes): IEEE square
// root and transcendental functions everywhere, approximate (2 ulp) division for shading
// (-prec-div=false), and IEEE-rounded division inside ray-primitive intersection so hit points
// match the CPU. Global fast math was rejected: it produced NaN pixels and a 0.85 % shading shift.
// Volume absorption uses the fast exponential, whose ~2 ulp error is far below the step error.
PT_HD float sqrtx(float x) { return sqrtf(x); }
#if defined(__CUDA_ARCH__)
__device__ inline float divx(float a, float b) { return __fdiv_rn(a, b); }
__device__ inline float expAbsorb(float x) { return __expf(x); }
#else
inline float divx(float a, float b) { return a / b; }
inline float expAbsorb(float x) { return expf(x); }
#endif

// ------------------------------------------------------------------ small float vector
struct V3 {
    float x = 0, y = 0, z = 0;
    V3() = default;
    PT_HD constexpr V3(float a, float b, float c) : x(a), y(b), z(c) {}
    PT_HD V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    PT_HD V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    PT_HD V3 operator*(float s) const { return {x * s, y * s, z * s}; }
    PT_HD V3 operator*(const V3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    PT_HD V3 operator/(float s) const { const float r = 1.0f / s; return {x * r, y * r, z * r}; }
    PT_HD V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    PT_HD float operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
PT_HD float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
PT_HD float dot3(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
PT_HD V3 cross3(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
PT_HD float len3(const V3& a) { return sqrtx(dot3(a, a)); }
PT_HD V3 norm3(const V3& a) { float l = len3(a); return l > 0 ? a / l : V3{0, 0, 1}; }
PT_HD V3 vmin3(const V3& a, const V3& b) { return {minf(a.x, b.x), minf(a.y, b.y), minf(a.z, b.z)}; }
PT_HD V3 vmax3(const V3& a, const V3& b) { return {maxf(a.x, b.x), maxf(a.y, b.y), maxf(a.z, b.z)}; }
PT_HD float lum(const V3& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }
PT_HD V3 lerp3(const V3& a, const V3& b, float t) { return a + (b - a) * t; }

// ------------------------------------------------------------------ RNG (PCG32), seeded per pixel and pass
struct Rng {
    uint64_t state;
    PT_HD explicit Rng(uint64_t seed) : state(seed * 6364136223846793005ULL + 1442695040888963407ULL) { next(); }
    PT_HD uint32_t next() {
        uint64_t old = state;
        state = old * 6364136223846793005ULL + 1442695040888963407ULL;
        uint32_t xs = uint32_t(((old >> 18u) ^ old) >> 27u);
        uint32_t rot = uint32_t(old >> 59u);
        return (xs >> rot) | (xs << ((32 - rot) & 31));
    }
    PT_HD float uniform() { return (next() >> 8) * (1.0f / 16777216.0f); }
};
PT_HD uint64_t pixelSeed(uint32_t pixel, uint32_t pass) {
    // splitmix64 of (pixel, pass): independent streams for every pixel and sample
    uint64_t z = (uint64_t(pass) << 32 | pixel) + 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

PT_HD void onb(const V3& n, V3& t, V3& b) {
    float s = n.z >= 0 ? 1.0f : -1.0f;
    float a = -1.0f / (s + n.z), bb = n.x * n.y * a;
    t = {1.0f + s * n.x * n.x * a, s * bb, -s * n.x};
    b = {bb, s + n.y * n.y * a, -n.y};
}
PT_HD V3 cosineSample(const V3& n, float u1, float u2) {
    float r = sqrtf(u1), phi = 2 * kPi * u2;
    V3 t, b;
    onb(n, t, b);
    return norm3(t * (r * cosf(phi)) + b * (r * sinf(phi)) + n * sqrtf(maxf(0.0f, 1 - u1)));
}
PT_HD V3 coneSample(const V3& axis, float cosMax, float u1, float u2) {
    float c = 1 - u1 * (1 - cosMax), s = sqrtf(maxf(0.0f, 1 - c * c)), phi = 2 * kPi * u2;
    V3 t, b;
    onb(axis, t, b);
    return norm3(t * (s * cosf(phi)) + b * (s * sinf(phi)) + axis * c);
}

// ------------------------------------------------------------------ scene data (plain arrays)
struct Material {
    V3 albedo{0.8f, 0.8f, 0.8f};
    float rough = 0.5f, metal = 0, opacity = 1, emissive = 0;
    uint32_t clip = 1;
};
enum PrimType : uint32_t { PSphere = 0, PCylinder = 1, PTriangle = 2 };
struct Prim { uint32_t type; uint32_t index; };
struct SphereP { V3 c; float r; uint32_t mat; uint32_t flags; };
struct CylP { V3 a, b; float r; uint32_t matA, matB; };
struct TriP { V3 v0, v1, v2, n0, n1, n2; uint32_t mat; };
struct BvhNode { V3 lo, hi; uint32_t left = 0; uint32_t first = 0; uint32_t count = 0; };
struct Hit { float t = 1e30f; V3 n; uint32_t mat = 0; bool ground = false; };
struct Light { V3 axis; float cosMax; V3 radiance; float weight; };

constexpr int kMaxLights = 4;

/// Everything a sample needs. Pointers refer to host memory (CPU) or device memory (CUDA).
struct Scene {
    const Material* mats = nullptr;
    const SphereP* spheres = nullptr;
    const CylP* cyls = nullptr;
    const TriP* tris = nullptr;
    const Prim* prims = nullptr;
    const BvhNode* nodes = nullptr;
    uint32_t nodeCount = 0;
    Light lights[kMaxLights];
    int lightCount = 0;
    // planes and environment
    bool clipOn = false;
    V3 clipN;
    float clipD = 0;
    bool groundOn = false, shadowsOn = true;
    float groundZ = 0;
    int preset = 0;
    V3 bgTop, bgBottom, envTop, envHor, envBot;
    float sceneR = 10;
    // orbital volume (normalized ψ on an n³ grid)
    const float* vol = nullptr;
    int volN = 0;
    V3 volC;
    float volH = 1, volInvSpan = 0.5f, volIso = 0.1f, volOpacity = 0.7f, volSigma = 1;   // volInvSpan = 1 / (2 volH)
    V3 volPos, volNeg;
    bool volSlice = false;
    V3 sliceN;
    float sliceD = 0;
    // camera
    V3 eyeRel, camF, camR, camU;
    float tanHalf = 0.27f, aspect = 1.6f, orthoH = 10;
    bool ortho = false;
    int w = 1, h = 1;
    // settings
    int maxBounces = 3;
    bool transparent = false;
};

// ------------------------------------------------------------------ intersection
PT_HD bool slab(const V3& o, const V3& inv, const V3& lo, const V3& hi, float tmax, float& tn) {
    float tx1 = (lo.x - o.x) * inv.x, tx2 = (hi.x - o.x) * inv.x;
    float t0 = minf(tx1, tx2), t1 = maxf(tx1, tx2);
    float ty1 = (lo.y - o.y) * inv.y, ty2 = (hi.y - o.y) * inv.y;
    t0 = maxf(t0, minf(ty1, ty2)); t1 = minf(t1, maxf(ty1, ty2));
    float tz1 = (lo.z - o.z) * inv.z, tz2 = (hi.z - o.z) * inv.z;
    t0 = maxf(t0, minf(tz1, tz2)); t1 = minf(t1, maxf(tz1, tz2));
    tn = t0;
    return t1 >= maxf(t0, 0.0f) && t0 < tmax;
}

PT_HD bool clipped(const Scene& S, const V3& p, uint32_t mat) { return S.clipOn && S.mats[mat].clip && dot3(S.clipN, p) > S.clipD; }

/// How translucent sheets (opacity < 1) are intersected.
enum TransMode : int { TransStochastic = 0, TransOpaque = 1, TransSkip = 2 };

// nearest valid hit in (tmin, hit.t); clipped hits are skipped, translucent sheets per `mode`
PT_HD bool intersectPrim(const Scene& S, const Prim& pr, const V3& o, const V3& d, float tmin, Hit& hit, Rng* rng, int mode = TransStochastic) {
    if (pr.type == PSphere) {
        const SphereP& s = S.spheres[pr.index];
        V3 oc = o - s.c;
        float b = dot3(oc, d), c = dot3(oc, oc) - s.r * s.r, disc = b * b - c;
        if (disc < 0) return false;
        float sq = sqrtx(disc);
        for (int k = 0; k < 2; ++k) {
            float t = k == 0 ? -b - sq : -b + sq;
            if (t <= tmin || t >= hit.t) continue;
            V3 p = o + d * t;
            if (clipped(S, p, s.mat)) continue;
            hit.t = t;
            hit.n = (p - s.c) * divx(1.0f, s.r);
            if (dot3(hit.n, d) > 0) hit.n = hit.n * -1.0f;   // inside of a clipped sphere
            hit.mat = s.mat;
            hit.ground = false;
            return true;
        }
        return false;
    }
    if (pr.type == PCylinder) {
        const CylP& c = S.cyls[pr.index];
        V3 ax = c.b - c.a, m = o - c.a;
        float dd = dot3(ax, ax), nd = dot3(d, ax), md = dot3(m, ax), mn = dot3(m, d), mm = dot3(m, m);
        float a = dd - nd * nd, k = mm - c.r * c.r, cc = dd * k - md * md, b = dd * mn - nd * md;
        if (fabsf(a) < 1e-12f) return false;
        float disc = b * b - a * cc;
        if (disc < 0) return false;
        float sq = sqrtx(disc);
        for (int q = 0; q < 2; ++q) {
            float t = q == 0 ? divx(-b - sq, a) : divx(-b + sq, a);
            if (t <= tmin || t >= hit.t) continue;
            float s = md + t * nd;
            if (s < 0 || s > dd) continue;
            V3 p = o + d * t;
            float frac = divx(s, dd);
            uint32_t mat = frac < 0.5f ? c.matA : c.matB;
            if (clipped(S, p, mat)) continue;
            V3 n = norm3(p - (c.a + ax * frac));
            if (dot3(n, d) > 0) n = n * -1.0f;
            hit.t = t;
            hit.n = n;
            hit.mat = mat;
            hit.ground = false;
            return true;
        }
        return false;
    }
    const TriP& tr = S.tris[pr.index];
    V3 e1 = tr.v1 - tr.v0, e2 = tr.v2 - tr.v0, pv = cross3(d, e2);
    float det = dot3(e1, pv);
    if (fabsf(det) < 1e-12f) return false;
    float inv = divx(1.0f, det);
    V3 tv = o - tr.v0;
    float u = dot3(tv, pv) * inv;
    if (u < 0 || u > 1) return false;
    V3 qv = cross3(tv, e1);
    float v = dot3(d, qv) * inv;
    if (v < 0 || u + v > 1) return false;
    float t = dot3(e2, qv) * inv;
    if (t <= tmin || t >= hit.t) return false;
    V3 p = o + d * t;
    if (clipped(S, p, tr.mat)) return false;
    const Material& m = S.mats[tr.mat];
    if (m.opacity < 0.999f && mode != TransOpaque) {
        // stochastic transparency: the sheet is hit with probability = opacity
        if (mode == TransSkip || !rng || rng->uniform() >= m.opacity) return false;
    }
    V3 n = norm3(tr.n0 * (1 - u - v) + tr.n1 * u + tr.n2 * v);
    if (dot3(n, d) > 0) n = n * -1.0f;
    hit.t = t;
    hit.n = n;
    hit.mat = tr.mat;
    hit.ground = false;
    return true;
}

PT_HD bool trace(const Scene& S, const V3& o, const V3& d, float tmin, float tmax, Hit& hit, Rng* rng, bool includeGround = true, int mode = TransStochastic) {
    hit.t = tmax;
    bool any = false;
    if (S.nodeCount) {
        V3 inv{1.0f / (fabsf(d.x) > 1e-12f ? d.x : 1e-12f), 1.0f / (fabsf(d.y) > 1e-12f ? d.y : 1e-12f), 1.0f / (fabsf(d.z) > 1e-12f ? d.z : 1e-12f)};
        uint32_t stack[64];
        int sp = 0;
        stack[sp++] = 0;
        while (sp) {
            const BvhNode& n = S.nodes[stack[--sp]];
            float tn;
            if (!slab(o, inv, n.lo, n.hi, hit.t, tn)) continue;
            if (n.count) {
                for (uint32_t i = n.first; i < n.first + n.count; ++i) any |= intersectPrim(S, S.prims[i], o, d, tmin, hit, rng, mode);
            } else if (sp < 62) {
                stack[sp++] = n.left;
                stack[sp++] = n.left + 1;
            }
        }
    }
    if (includeGround && S.groundOn && d.z < -1e-6f) {
        float t = (S.groundZ - o.z) / d.z;
        if (t > tmin && t < hit.t) {
            hit.t = t;
            hit.n = {0, 0, 1};
            hit.ground = true;
            any = true;
        }
    }
    return any;
}

PT_HD bool occluded(const Scene& S, const V3& o, const V3& d, Rng& rng) {
    Hit h;
    return trace(S, o, d, 1e-3f, 1e30f, h, &rng, false);
}

// ------------------------------------------------------------------ shading
PT_HD V3 envBase(const Scene& S, const V3& R) {
    float z = clampf(R.z, -1.0f, 1.0f);
    return z > 0 ? lerp3(S.envHor, S.envTop, powf(z, 0.55f)) : lerp3(S.envHor, S.envBot, powf(-z, 0.45f));
}

PT_HD V3 background(const Scene& S, float px, float py) {
    // px, py in [0,1], py = 0 at the top (matches background.frag, which measures from (0.5, 0.42)
    // in framebuffer uv with the origin bottom-left)
    float yTop = 1.0f - py;
    float s = yTop * yTop * (3 - 2 * yTop);
    V3 c = lerp3(S.bgBottom, S.bgTop, s);
    float qx = (px - 0.5f) * S.aspect, qy = (1.0f - py) - 0.42f;
    float r = sqrtf(qx * qx + qy * qy);
    if (S.preset == 2) c += V3{0.010f, 0.014f, 0.034f} * expf(-r * r * 3.0f);
    else if (S.preset == 1) c += V3{0.06f, 0.06f, 0.06f} * expf(-r * r * 2.2f);
    else c += V3{0.020f, 0.022f, 0.026f} * expf(-r * r * 2.6f);
    float v = clampf((r - 0.45f) / 0.70f, 0.0f, 1.0f);
    return c * (1.0f - 0.22f * v * v * (3 - 2 * v));
}

PT_HD float ggxD(float NdH, float a) {
    float a2 = a * a, d = NdH * NdH * (a2 - 1) + 1;
    return a2 / (kPi * d * d);
}
PT_HD float smithG(float NdV, float NdL, float a) {
    float k = a * 0.5f;
    return (NdV / (NdV * (1 - k) + k)) * (NdL / (NdL * (1 - k) + k));
}
PT_HD V3 brdf(const Material& m, const V3& N, const V3& V, const V3& L) {
    float NdL = dot3(N, L), NdV = maxf(dot3(N, V), 1e-4f);
    if (NdL <= 0) return {};
    V3 H = norm3(V + L);
    // clamped to [0, 1]: rounding can push a dot product of unit vectors just past 1, and a negative
    // base would turn the Fresnel power into NaN under fast math
    float NdH = clampf(dot3(N, H), 0.0f, 1.0f), VdH = clampf(dot3(V, H), 0.0f, 1.0f);
    float a = maxf(0.02f, m.rough * m.rough);
    V3 F0 = lerp3(V3{0.04f, 0.04f, 0.04f}, m.albedo, m.metal);
    float fw = powf(1 - VdH, 5.0f);
    V3 F = F0 + (V3{1, 1, 1} - F0) * fw;
    V3 spec = F * (ggxD(NdH, a) * smithG(NdV, NdL, a) / (4 * NdV * NdL));
    V3 kd = (V3{1, 1, 1} - F) * (1 - m.metal);
    return kd * m.albedo * (1.0f / kPi) + spec;
}

PT_HD float psiAt(const Scene& S, const V3& p) {
    const int n = S.volN;
    V3 u = (p - S.volC) * S.volInvSpan + V3{0.5f, 0.5f, 0.5f};
    float fx = u.x * (n - 1), fy = u.y * (n - 1), fz = u.z * (n - 1);
    if (fx < 0 || fy < 0 || fz < 0 || fx > n - 1 || fy > n - 1 || fz > n - 1) return 0;
    int ix = int(fx), iy = int(fy), iz = int(fz);
    ix = ix < n - 2 ? ix : n - 2;
    iy = iy < n - 2 ? iy : n - 2;
    iz = iz < n - 2 ? iz : n - 2;
    float ax = fx - ix, ay = fy - iy, az = fz - iz;
    const float* g = S.vol;
    const size_t sy = size_t(n), sz = size_t(n) * n;
    const size_t b = size_t(iz) * sz + size_t(iy) * sy + size_t(ix);
    float c00 = g[b] * (1 - ax) + g[b + 1] * ax;
    float c10 = g[b + sy] * (1 - ax) + g[b + sy + 1] * ax;
    float c01 = g[b + sz] * (1 - ax) + g[b + sz + 1] * ax;
    float c11 = g[b + sz + sy] * (1 - ax) + g[b + sz + sy + 1] * ax;
    return (c00 * (1 - ay) + c10 * ay) * (1 - az) + (c01 * (1 - ay) + c11 * ay) * az;
}

PT_HD V3 sampleVolume(const Scene& S, const V3& o, const V3& d, float tSurf, float jitter, float& transmittance) {
    transmittance = 1;
    if (!S.vol || S.volN < 2) return {};
    V3 lo = S.volC - V3{S.volH, S.volH, S.volH}, hi = S.volC + V3{S.volH, S.volH, S.volH};
    V3 inv{1.0f / (fabsf(d.x) > 1e-9f ? d.x : 1e-9f), 1.0f / (fabsf(d.y) > 1e-9f ? d.y : 1e-9f), 1.0f / (fabsf(d.z) > 1e-9f ? d.z : 1e-9f)};
    V3 t0 = (lo - o) * inv, t1 = (hi - o) * inv;
    float tn = maxf(maxf(minf(t0.x, t1.x), minf(t0.y, t1.y)), maxf(minf(t0.z, t1.z), 0.0f));
    float tf = minf(minf(maxf(t0.x, t1.x), maxf(t0.y, t1.y)), minf(maxf(t0.z, t1.z), tSurf));
    if (tn >= tf) return {};
    V3 acc;
    float A = 0;
    if (S.volSlice) {
        float den = dot3(S.sliceN, d);
        if (fabsf(den) < 1e-5f) return {};
        float ts = (S.sliceD - dot3(S.sliceN, o)) / den;
        if (ts < tn || ts > tf) return {};
        float psi = psiAt(S, o + d * ts), a = fabsf(psi);
        V3 phase = psi >= 0 ? S.volPos : S.volNeg;
        float v = sqrtf(a);
        float alpha = clampf(S.volOpacity * (0.15f + 0.85f * v), 0.0f, 1.0f);
        transmittance = 1 - alpha;
        return phase * (v * 1.4f) * alpha;
    }
    const int steps = 200;
    float dt = (tf - tn) / steps;
    float t = tn + dt * jitter;
    float prevA = fabsf(psiAt(S, o + d * t));
    const float levels[3] = {1.0f, 2.4f, 5.2f};
    const V3 key = S.lightCount ? S.lights[0].axis : V3{0, 0, 1};
    for (int i = 0; i < steps && A < 0.985f; ++i) {
        t += dt;
        V3 p = o + d * t;
        float psi = psiAt(S, p), a = fabsf(psi), rho = a * a;
        V3 phase = psi >= 0 ? S.volPos : S.volNeg;
        for (int k = 0; k < 3; ++k) {
            float Lv = S.volIso * levels[k];
            if (Lv < 1 && (a - Lv) * (prevA - Lv) < 0) {
                float e = 0.5f * S.volH / 160.0f;
                V3 gr{fabsf(psiAt(S, p + V3{e, 0, 0})) - fabsf(psiAt(S, p - V3{e, 0, 0})),
                      fabsf(psiAt(S, p + V3{0, e, 0})) - fabsf(psiAt(S, p - V3{0, e, 0})),
                      fabsf(psiAt(S, p + V3{0, 0, e})) - fabsf(psiAt(S, p - V3{0, 0, e}))};
                V3 nn = len3(gr) > 0 ? norm3(gr) * -1.0f : d * -1.0f;
                float facing = fabsf(dot3(nn, d));
                float lit = 0.45f + 0.55f * maxf(dot3(nn, key), 0.0f);
                float sa = clampf((k == 0 ? 0.16f : 0.10f) * S.volOpacity * (2.6f + (0.6f - 2.6f) * facing), 0.0f, 0.6f);
                acc += phase * (lit * sa * 1.6f * (1 - A));
                A += (1 - A) * sa;
            }
        }
        float s = clampf((a - S.volIso * 0.55f) / (S.volIso * 0.70f), 0.0f, 1.0f);
        float inside = s * s * (3 - 2 * s);
        float dens = rho * S.volSigma * (0.12f + 0.88f * inside);
        float alpha = 1 - expAbsorb(-dens * dt);
        acc += phase * ((0.35f + 2.4f * a) * alpha * (1 - A));   // sqrt(rho) = |psi|
        A += (1 - A) * alpha;
        prevA = a;
    }
    transmittance = 1 - A;
    return acc;
}

struct Sample { V3 color; float alpha; };

PT_HD Sample radiance(const Scene& S, const V3& o0, const V3& d0, float px, float py, Rng& rng) {
    Sample out{{}, 1.0f};
    V3 o = o0, d = d0, throughput{1, 1, 1}, L;
    for (int bounce = 0; bounce <= S.maxBounces; ++bounce) {
        Hit hit;
        const bool hitAny = trace(S, o, d, 1e-4f, 1e30f, hit, &rng);
        if (bounce == 0) {
            float T = 1;
            V3 ve = sampleVolume(S, o, d, hitAny ? hit.t : 1e30f, rng.uniform(), T);
            L += ve;
            throughput = throughput * T;
            if (!hitAny) {
                if (S.transparent) { out.alpha = 1 - T; out.color = L; return out; }
                L += background(S, px, py) * throughput;
                out.color = L;
                return out;
            }
        }
        if (!hitAny) {
            L += throughput * envBase(S, d);
            break;
        }
        const V3 p = o + d * hit.t;
        if (hit.ground) {
            if (bounce == 0) {
                // shadow catcher: the backdrop darkened by occlusion of the key light and the sky
                V3 bg = background(S, px, py);
                float vis = 1;
                if (S.shadowsOn && S.lightCount) {
                    V3 ldir = coneSample(S.lights[0].axis, S.lights[0].cosMax, rng.uniform(), rng.uniform());
                    float key = occluded(S, p + V3{0, 0, 1e-3f}, ldir, rng) ? 0.0f : 1.0f;
                    V3 adir = cosineSample({0, 0, 1}, rng.uniform(), rng.uniform());
                    Hit ah;
                    float ao = trace(S, p + V3{0, 0, 1e-3f}, adir, 1e-3f, S.sceneR * 0.6f, ah, &rng, false) ? 0.0f : 1.0f;
                    vis = 0.62f * key + 0.38f * ao;
                }
                float strength = S.preset == 1 ? 0.55f : 0.70f;
                if (S.transparent) {
                    out.alpha = (1 - vis) * strength;
                    out.color = L;
                    return out;
                }
                L += throughput * (bg * (1 - strength * (1 - vis)));
                out.color = L;
                return out;
            }
            // indirect: the floor reflects a little of the backdrop tone
            V3 ga = S.bgBottom * 0.9f;
            V3 n{0, 0, 1};
            for (int li = 0; li < S.lightCount; ++li) {
                const Light& lt = S.lights[li];
                V3 ldir = coneSample(lt.axis, lt.cosMax, rng.uniform(), rng.uniform());
                float c = maxf(0.0f, ldir.z);
                if (c > 0 && !occluded(S, p + n * 1e-3f, ldir, rng)) L += throughput * ga * lt.radiance * (c * 2 * kPi * (1 - lt.cosMax) / kPi);
            }
            throughput = throughput * ga;
            o = p + n * 1e-3f;
            d = cosineSample(n, rng.uniform(), rng.uniform());
            continue;
        }
        const Material& m = S.mats[hit.mat];
        V3 N = hit.n, V = d * -1.0f;
        if (m.emissive > 0) L += throughput * m.albedo * (m.emissive * 0.35f);
        // next-event estimation of the softbox lights
        for (int li = 0; li < S.lightCount; ++li) {
            const Light& lt = S.lights[li];
            V3 ldir = coneSample(lt.axis, lt.cosMax, rng.uniform(), rng.uniform());
            if (dot3(N, ldir) <= 0) continue;
            if (occluded(S, p + N * 1e-3f, ldir, rng)) continue;
            const float omega = 2 * kPi * (1 - lt.cosMax);
            L += throughput * brdf(m, N, V, ldir) * lt.radiance * (dot3(N, ldir) * omega);
        }
        // bounce: mixture of GGX and cosine sampling
        const float ps = clampf(0.25f + 0.5f * m.metal + 0.25f * (1 - m.rough), 0.1f, 0.9f);
        V3 nd;
        const float a = maxf(0.02f, m.rough * m.rough);
        if (rng.uniform() < ps) {
            float u1 = rng.uniform(), u2 = rng.uniform();
            float cosT = sqrtf((1 - u1) / (1 + (a * a - 1) * u1)), sinT = sqrtf(maxf(0.0f, 1 - cosT * cosT)), phi = 2 * kPi * u2;
            V3 t, b;
            onb(N, t, b);
            V3 H = norm3(t * (sinT * cosf(phi)) + b * (sinT * sinf(phi)) + N * cosT);
            nd = norm3(H * (2 * dot3(V, H)) - V);
        } else {
            nd = cosineSample(N, rng.uniform(), rng.uniform());
        }
        float NdL = dot3(N, nd);
        if (NdL <= 0) break;
        V3 H = norm3(V + nd);
        float NdH = maxf(dot3(N, H), 0.0f), VdH = maxf(dot3(V, H), 1e-4f);
        float pdfSpec = ggxD(NdH, a) * NdH / (4 * VdH);
        float pdfDiff = NdL / kPi;
        float pdf = ps * pdfSpec + (1 - ps) * pdfDiff;
        if (pdf < 1e-6f) break;
        throughput = throughput * brdf(m, N, V, nd) * (NdL / pdf);
        // Russian roulette after two bounces
        if (bounce >= 2) {
            float q = clampf(maxf(throughput.x, maxf(throughput.y, throughput.z)), 0.05f, 0.95f);
            if (rng.uniform() > q) break;
            throughput = throughput / q;
        }
        o = p + N * 1e-3f;
        d = nd;
    }
    // firefly clamp (bounded indirect contribution); a non-finite sample (degenerate geometry)
    // contributes nothing instead of poisoning the pixel's running mean
    float l = lum(L);
    if (!(l < 3.0e38f) || !(L.x == L.x && L.y == L.y && L.z == L.z)) L = V3{};
    else if (l > 24.0f) L = L * (24.0f / l);
    out.color = L;
    return out;
}

PT_HD void cameraRay(const Scene& S, float sx, float sy, V3& o, V3& d) {
    // sx, sy in pixels (sub-pixel jittered), y down
    float nx = (sx / S.w) * 2 - 1, ny = 1 - (sy / S.h) * 2;
    if (S.ortho) {
        float hh = S.orthoH, ww = S.orthoH * S.aspect;
        o = S.eyeRel + S.camR * (nx * ww) + S.camU * (ny * hh) - S.camF * (S.sceneR * 4.0f);
        d = S.camF;
    } else {
        o = S.eyeRel;
        d = norm3(S.camF + S.camR * (nx * S.tanHalf * S.aspect) + S.camU * (ny * S.tanHalf));
    }
}

/// One sample of pixel (x, y) for pass `pass`: R2 low-discrepancy sub-pixel jitter (decorrelated
/// per pixel) and an independent random stream per pixel and pass, identical on CPU and GPU.
PT_HD Sample pixelSample(const Scene& S, int x, int y, int pass) {
    float fj = 0.5f + 0.7548776662f * pass + 0.137f * float(x * 7 + y * 13 % 17);
    float gj = 0.5f + 0.5698402910f * pass + 0.271f * float(y * 5 + x * 11 % 19);
    float jx = fj - floorf(fj), jy = gj - floorf(gj);
    V3 o, d;
    cameraRay(S, x + jx, y + jy, o, d);
    Rng rng(pixelSeed(uint32_t(y) * uint32_t(S.w) + uint32_t(x), uint32_t(pass)));
    return radiance(S, o, d, (x + jx) / S.w, (y + jy) / S.h, rng);
}

/// Denoiser guides and overlay depth from one deterministic ray through the pixel centre. Normal and
/// depth come from the first surface with translucent sheets skipped (so overlays composite as in the
/// raster view and edges seen through a sheet survive the filter); the albedo guide blends the
/// nearest sheet in front of it by its opacity, so a sheet's pixels stay distinct from the backdrop.
/// (Guides from a random first sample let sheet colour bleed into the surrounding background.)
struct Guide { V3 normal, albedo; float depth; };
PT_HD Guide pixelGuide(const Scene& S, int x, int y) {
    Guide g{{0, 0, 0}, {0, 0, 0}, 0};
    const float px = (x + 0.5f) / S.w, py = (y + 0.5f) / S.h;
    V3 o, d;
    cameraRay(S, x + 0.5f, y + 0.5f, o, d);
    Hit hit;
    float far = 1e30f;
    if (trace(S, o, d, 1e-4f, far, hit, nullptr, true, TransSkip)) {
        g.depth = hit.t;
        g.normal = hit.n;
        g.albedo = hit.ground ? background(S, px, py) : S.mats[hit.mat].albedo;
        far = hit.t;
    } else {
        g.albedo = background(S, px, py);
    }
    Hit sheet;
    if (trace(S, o, d, 1e-4f, far, sheet, nullptr, true, TransOpaque) && !sheet.ground) {
        const Material& m = S.mats[sheet.mat];
        g.albedo = lerp3(g.albedo, m.albedo, m.opacity);
    }
    return g;
}

/// Adaptive sampling test: true when the pixel's mean luminance has converged.
PT_HD bool converged(float lumSum, float lumSq, int c) {
    float mean = lumSum / c, var = maxf(0.0f, lumSq / c - mean * mean);
    return sqrtf(var / c) <= 0.004f + 0.012f * mean;
}

// ------------------------------------------------------------------ denoise (one à-trous level)
/// Edge-avoiding à-trous wavelet tap set (5×5) guided by normal, depth and albedo.
PT_HD V3 atrousPixel(const V3* cur, const V3* aovN, const V3* aovA, const float* aovD, int w, int h, int x, int y, int step, float sigmaL) {
    const float kernel[3] = {3.0f / 8, 1.0f / 4, 1.0f / 16};
    const size_t i = size_t(y) * w + x;
    const V3 cn = aovN[i], ca = aovA[i];
    const float cd = aovD[i], cl = lum(cur[i]);
    const bool cnValid = len3(cn) >= 0.5f;
    V3 acc;
    float wsum = 0;
    for (int dy = -2; dy <= 2; ++dy) {
        int yy = y + dy * step;
        if (yy < 0 || yy >= h) continue;
        for (int dx = -2; dx <= 2; ++dx) {
            int xx = x + dx * step;
            if (xx < 0 || xx >= w) continue;
            const size_t j = size_t(yy) * w + xx;
            float k = kernel[dx < 0 ? -dx : dx] * kernel[dy < 0 ? -dy : dy];
            const bool njValid = len3(aovN[j]) >= 0.5f;
            float wn = (cnValid && njValid) ? powf(maxf(0.0f, dot3(cn, aovN[j])), 32.0f) : ((!cnValid && !njValid) ? 1.0f : 0.0f);
            float dz = fabsf(cd - aovD[j]) / (0.02f * maxf(cd, 1e-3f) + 1e-4f);
            float wz = expf(-dz);
            V3 da = ca - aovA[j];
            float wa = expf(-dot3(da, da) * 60.0f);
            float dl = fabsf(cl - lum(cur[j])) / (sigmaL * (1 + cl) * float(step) + 1e-4f);
            float wl = expf(-dl);
            float wt = k * wn * wz * wa * wl;
            acc += cur[j] * wt;
            wsum += wt;
        }
    }
    return wsum > 0 ? acc / wsum : cur[i];
}

} // namespace pt
} // namespace forma
