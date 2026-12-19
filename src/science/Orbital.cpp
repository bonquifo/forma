#include "Orbital.h"
#include <QStringList>
#include <QtConcurrent/QtConcurrentMap>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <numeric>
#include <random>

namespace forma {
namespace {

const char* kL = "spdfghi";

double factorial(int n) {
    double f = 1;
    for (int i = 2; i <= n; ++i) f *= i;
    return f;
}

// Generalised Laguerre polynomial L_k^alpha(x) by recurrence.
double laguerre(int k, double alpha, double x) {
    if (k == 0) return 1.0;
    double L0 = 1.0, L1 = 1.0 + alpha - x;
    for (int i = 1; i < k; ++i) {
        double L2 = ((2 * i + 1 + alpha - x) * L1 - (i + alpha) * L0) / (i + 1);
        L0 = L1;
        L1 = L2;
    }
    return L1;
}

// Associated Legendre P_l^m(x), m >= 0, WITHOUT the Condon–Shortley phase.
double assocLegendre(int l, int m, double x) {
    double pmm = 1.0;
    if (m > 0) {
        double somx2 = std::sqrt(std::max(0.0, (1.0 - x) * (1.0 + x)));
        double fact = 1.0;
        for (int i = 1; i <= m; ++i) { pmm *= fact * somx2; fact += 2.0; }
    }
    if (l == m) return pmm;
    double pmmp1 = x * (2 * m + 1) * pmm;
    if (l == m + 1) return pmmp1;
    double pll = 0;
    for (int ll = m + 2; ll <= l; ++ll) {
        pll = (x * (2 * ll - 1) * pmmp1 - (ll + m - 1) * pmm) / (ll - m);
        pmm = pmmp1;
        pmmp1 = pll;
    }
    return pll;
}

const char* realSuffix(int l, int m) {
    switch (l) {
    case 0: return "";
    case 1: return m == 1 ? "x" : (m == -1 ? "y" : "z");
    case 2:
        switch (m) { case -2: return "xy"; case -1: return "yz"; case 0: return "z2"; case 1: return "xz"; case 2: return "x2-y2"; }
        break;
    case 3:
        switch (m) {
        case -3: return "y(3x2-y2)"; case -2: return "xyz"; case -1: return "yz2"; case 0: return "z3";
        case 1: return "xz2"; case 2: return "z(x2-y2)"; case 3: return "x(x2-3y2)";
        }
        break;
    default: break;
    }
    return nullptr;
}

QString prettySuffix(const QString& s, bool html) {
    QString t = s;
    if (html) {
        t.replace(QStringLiteral("2"), QStringLiteral("<sup>2</sup>")).replace(QStringLiteral("3"), QStringLiteral("<sup>3</sup>"));
        t.replace(QStringLiteral("<sup>3</sup>x"), QStringLiteral("3x"));
        t.replace(QStringLiteral("(<sup>3</sup>"), QStringLiteral("(3"));
    } else {
        t.replace(QStringLiteral("x2"), QStringLiteral("x\u00B2")).replace(QStringLiteral("y2"), QStringLiteral("y\u00B2"))
            .replace(QStringLiteral("z2"), QStringLiteral("z\u00B2")).replace(QStringLiteral("z3"), QStringLiteral("z\u00B3"));
    }
    return t;
}

// SplitMix64 + xoshiro256** for platform-independent reproducible sampling.
struct Rng {
    uint64_t s[4];
    explicit Rng(uint64_t seed) {
        uint64_t z = seed;
        for (auto& v : s) {
            z += 0x9E3779B97F4A7C15ull;
            uint64_t x = z;
            x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
            x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
            v = x ^ (x >> 31);
        }
    }
    static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    uint64_t next() {
        uint64_t r = rotl(s[1] * 5, 7) * 9, t = s[1] << 17;
        s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3]; s[2] ^= t; s[3] = rotl(s[3], 45);
        return r;
    }
    double uniform() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
};

} // namespace

QString orbitalKey(const OrbitalId& o) {
    QString base = QString::number(o.n) + QLatin1Char(kL[std::clamp(o.l, 0, 6)]);
    const char* s = realSuffix(o.l, o.m);
    if (s && *s) return base + QLatin1Char('_') + QString::fromLatin1(s);
    if (o.l == 0) return base;
    return base + QStringLiteral("_m%1").arg(o.m);
}

QString orbitalLabel(const OrbitalId& o) {
    QString base = QString::number(o.n) + QLatin1Char(kL[std::clamp(o.l, 0, 6)]);
    const char* s = realSuffix(o.l, o.m);
    if (s && *s) return base + QLatin1Char(' ') + prettySuffix(QString::fromLatin1(s), false);
    if (o.l == 0) return base;
    return base + QStringLiteral(" (m=%1)").arg(o.m);
}

QString orbitalHtml(const OrbitalId& o) {
    QString base = QString::number(o.n) + QLatin1Char(kL[std::clamp(o.l, 0, 6)]);
    const char* s = realSuffix(o.l, o.m);
    if (s && *s) return base + QStringLiteral("<sub>%1</sub>").arg(prettySuffix(QString::fromLatin1(s), true));
    return base;
}

bool orbitalFromKey(const QString& key, OrbitalId& out) {
    for (const OrbitalId& o : allowedOrbitals(7))
        if (orbitalKey(o) == key) { out = o; return true; }
    return false;
}

std::vector<OrbitalId> allowedOrbitals(int maxN) {
    std::vector<OrbitalId> v;
    for (int n = 1; n <= maxN; ++n)
        for (int l = 0; l < n; ++l)
            for (int m = -l; m <= l; ++m) v.push_back({n, l, m});
    return v;
}

QString quantumRuleText() {
    return QStringLiteral("Allowed: n \u2265 1, 0 \u2264 l \u2264 n\u22121, \u2212l \u2264 m \u2264 l. Real orbitals combine \u00B1m into cos/sin forms.");
}

double radialR(int n, int l, double r, double Z) {
    double rho = 2.0 * Z * r / n;
    double norm = std::sqrt(std::pow(2.0 * Z / n, 3) * factorial(n - l - 1) / (2.0 * n * factorial(n + l)));
    return norm * std::exp(-rho / 2.0) * std::pow(rho, l) * laguerre(n - l - 1, 2 * l + 1, rho);
}

double realYlm(int l, int m, const Vec3& d) {
    double ct = clampd(d.z, -1, 1);
    double phi = std::atan2(d.y, d.x);
    int am = std::abs(m);
    double N = std::sqrt((2 * l + 1) / (4 * kPi) * factorial(l - am) / factorial(l + am));
    double P = assocLegendre(l, am, ct);
    if (m == 0) return N * P;
    if (m > 0) return std::sqrt(2.0) * N * P * std::cos(am * phi);
    return std::sqrt(2.0) * N * P * std::sin(am * phi);
}

double psi(const OrbitalId& o, const Vec3& p, double Z) {
    double r = length(p);
    if (r < 1e-12) return o.l == 0 ? radialR(o.n, 0, 0, Z) * realYlm(0, 0, {0, 0, 1}) : 0.0;
    return radialR(o.n, o.l, r, Z) * realYlm(o.l, o.m, p / r);
}

std::vector<double> radialNodes(int n, int l, double Z) {
    std::vector<double> roots;
    int k = n - l - 1;
    if (k <= 0) return roots;
    // bracket sign changes of L_k^{2l+1}(rho) on a fine grid, refine by bisection
    double alpha = 2 * l + 1;
    double maxRho = 4.0 * (k + alpha) + 10.0;
    const int steps = 20000;
    double prev = laguerre(k, alpha, 1e-9), x0 = 1e-9;
    for (int i = 1; i <= steps && int(roots.size()) < k; ++i) {
        double x1 = maxRho * i / steps;
        double v = laguerre(k, alpha, x1);
        if ((prev < 0) != (v < 0)) {
            double a = x0, b = x1, fa = prev;
            for (int it = 0; it < 80; ++it) {
                double mid = 0.5 * (a + b), fm = laguerre(k, alpha, mid);
                if ((fa < 0) == (fm < 0)) { a = mid; fa = fm; } else b = mid;
            }
            roots.push_back(0.5 * (a + b) * n / (2.0 * Z));
        }
        prev = v;
        x0 = x1;
    }
    return roots;
}

std::vector<NodalSurface> nodalSurfaces(const OrbitalId& o, double Z) {
    std::vector<NodalSurface> out;
    auto plane = [&](Vec3 nrm, const char* d) { out.push_back({NodalSurface::Plane, normalize(nrm), 0, QString::fromUtf8(d)}); };
    auto cone = [&](double halfAngle, const char* d) { out.push_back({NodalSurface::Cone, {0, 0, 1}, halfAngle, QString::fromUtf8(d)}); };
    int l = o.l, m = o.m;
    if (l == 1) {
        if (m == 0) plane({0, 0, 1}, "xy plane (z = 0)");
        if (m == 1) plane({1, 0, 0}, "yz plane (x = 0)");
        if (m == -1) plane({0, 1, 0}, "xz plane (y = 0)");
    } else if (l == 2) {
        switch (m) {
        case -2: plane({1, 0, 0}, "yz plane (x = 0)"); plane({0, 1, 0}, "xz plane (y = 0)"); break;
        case -1: plane({0, 1, 0}, "xz plane (y = 0)"); plane({0, 0, 1}, "xy plane (z = 0)"); break;
        case 1: plane({1, 0, 0}, "yz plane (x = 0)"); plane({0, 0, 1}, "xy plane (z = 0)"); break;
        case 2: plane({1, -1, 0}, "plane x = y"); plane({1, 1, 0}, "plane x = \u2212y"); break;
        case 0: cone(std::acos(1.0 / std::sqrt(3.0)), "cone \u03B8 = 54.74\u00B0"); break;
        }
    } else if (l == 3) {
        switch (m) {
        case 0: plane({0, 0, 1}, "xy plane (z = 0)"); cone(std::acos(std::sqrt(3.0 / 5.0)), "cone \u03B8 = 39.23\u00B0"); break;
        case 1: plane({1, 0, 0}, "yz plane (x = 0)"); cone(std::acos(1.0 / std::sqrt(5.0)), "cone \u03B8 = 63.43\u00B0"); break;
        case -1: plane({0, 1, 0}, "xz plane (y = 0)"); cone(std::acos(1.0 / std::sqrt(5.0)), "cone \u03B8 = 63.43\u00B0"); break;
        case 2: plane({0, 0, 1}, "xy plane (z = 0)"); plane({1, -1, 0}, "plane x = y"); plane({1, 1, 0}, "plane x = \u2212y"); break;
        case -2: plane({1, 0, 0}, "yz plane (x = 0)"); plane({0, 1, 0}, "xz plane (y = 0)"); plane({0, 0, 1}, "xy plane (z = 0)"); break;
        case 3: plane({0, 1, 0}, "xz plane (y = 0)"); plane({std::sin(kPi / 3), -std::cos(kPi / 3), 0}, "plane \u03C6 = 60\u00B0");
                plane({std::sin(2 * kPi / 3), -std::cos(2 * kPi / 3), 0}, "plane \u03C6 = 120\u00B0"); break;
        case -3: plane({1, 0, 0}, "yz plane (x = 0)"); plane({std::sin(kPi / 6), -std::cos(kPi / 6), 0}, "plane \u03C6 = 30\u00B0");
                 plane({std::sin(5 * kPi / 6), -std::cos(5 * kPi / 6), 0}, "plane \u03C6 = 150\u00B0"); break;
        }
    }
    for (double r : radialNodes(o.n, o.l, Z))
        out.push_back({NodalSurface::Sphere, {0, 0, 1}, r, QStringLiteral("radial node r = %1 a\u2080").arg(r, 0, 'f', 3)});
    return out;
}

double enclosingRadius(int n, int l, double Z, double fraction) {
    double rmax = 10.0 * n * n / Z + 20.0;
    const int steps = 20000;
    double acc = 0, dr = rmax / steps;
    for (int i = 0; i < steps; ++i) {
        double r = (i + 0.5) * dr;
        double R = radialR(n, l, r, Z);
        acc += R * R * r * r * dr;
        if (acc >= fraction) return r;
    }
    return rmax;
}

OrbitalGrid evaluateGrid(const OrbitalId& o, double Z, int samples, double half) {
    OrbitalGrid g;
    g.n = std::clamp(samples, 8, 512);
    g.half = half;
    g.step = 2.0 * half / (g.n - 1);
    g.psi.assign(size_t(g.n) * g.n * g.n, 0.0f);
    std::vector<int> slices(g.n);
    std::iota(slices.begin(), slices.end(), 0);
    std::vector<double> sliceInt(g.n, 0.0);
    std::vector<float> sliceMax(g.n, 0.0f);
    QtConcurrent::blockingMap(slices, [&](int k) {
        double z = -half + k * g.step;
        double acc = 0;
        float mx = 0;
        for (int j = 0; j < g.n; ++j) {
            double y = -half + j * g.step;
            for (int i = 0; i < g.n; ++i) {
                double x = -half + i * g.step;
                double v = psi(o, {x, y, z}, Z);
                g.psi[(size_t(k) * g.n + j) * g.n + i] = float(v);
                acc += v * v;
                mx = std::max(mx, float(std::abs(v)));
            }
        }
        sliceInt[k] = acc;
        sliceMax[k] = mx;
    });
    double dv = g.step * g.step * g.step;
    g.integral = std::accumulate(sliceInt.begin(), sliceInt.end(), 0.0) * dv;
    g.maxAbs = *std::max_element(sliceMax.begin(), sliceMax.end());
    return g;
}

ProbabilitySamples sampleDensity(const OrbitalId& o, double Z, int count, uint64_t seed) {
    ProbabilitySamples s;
    count = std::clamp(count, 0, 20'000'000);
    s.pos.reserve(count);
    s.sign.reserve(count);
    Rng rng(seed);
    // Radial inverse CDF of r²R² on a fine table.
    double rmax = enclosingRadius(o.n, o.l, Z, 0.99999);
    const int N = 8192;
    std::vector<double> cdf(N + 1, 0.0);
    double dr = rmax / N;
    for (int i = 0; i < N; ++i) {
        double r = (i + 0.5) * dr, R = radialR(o.n, o.l, r, Z);
        cdf[i + 1] = cdf[i] + R * R * r * r * dr;
    }
    for (double& c : cdf) c /= cdf.back();
    // Angular: rejection on the sphere against max |Y|² (bounded numerically).
    double ymax = 0;
    for (int i = 0; i < 4000; ++i) {
        double ct = -1 + 2.0 * (i + 0.5) / 4000;
        for (int j = 0; j < 64; ++j) {
            double ph = 2 * kPi * j / 64, st = std::sqrt(1 - ct * ct);
            double y = realYlm(o.l, o.m, {st * std::cos(ph), st * std::sin(ph), ct});
            ymax = std::max(ymax, y * y);
        }
    }
    ymax *= 1.05;
    for (int c = 0; c < count; ++c) {
        double u = rng.uniform();
        auto it = std::lower_bound(cdf.begin(), cdf.end(), u);
        int idx = std::clamp(int(it - cdf.begin()) - 1, 0, N - 1);
        double t = (u - cdf[idx]) / std::max(1e-300, cdf[idx + 1] - cdf[idx]);
        double r = (idx + t) * dr;
        Vec3 dir;
        for (int guard = 0; guard < 100000; ++guard) {
            double ct = 2 * rng.uniform() - 1, ph = 2 * kPi * rng.uniform(), st = std::sqrt(std::max(0.0, 1 - ct * ct));
            dir = {st * std::cos(ph), st * std::sin(ph), ct};
            double y = realYlm(o.l, o.m, dir);
            if (rng.uniform() * ymax <= y * y) break;
        }
        Vec3 p = dir * r;
        s.pos.push_back(p);
        s.sign.push_back(psi(o, p, Z) >= 0 ? int8_t(1) : int8_t(-1));
    }
    return s;
}

double normalizationQuadrature(const OrbitalId& o, double Z) {
    // radial: composite Simpson on [0, rmax]; angular: product Gauss-Legendre(cosθ) × uniform φ
    double rmax = enclosingRadius(o.n, o.l, Z, 0.9999999) * 1.5;
    const int NR = 4000;
    double hr = rmax / NR, radial = 0;
    for (int i = 0; i <= NR; ++i) {
        double r = i * hr, R = radialR(o.n, o.l, r, Z);
        double w = (i == 0 || i == NR) ? 1 : (i % 2 ? 4 : 2);
        radial += w * R * R * r * r;
    }
    radial *= hr / 3.0;
    const int NT = 64, NP = 128;
    // Gauss–Legendre nodes via Newton iteration
    std::vector<double> x(NT), w(NT);
    for (int i = 0; i < NT; ++i) {
        double z = std::cos(kPi * (i + 0.75) / (NT + 0.5)), pp = 0;
        for (int it = 0; it < 100; ++it) {
            double p1 = 1, p2 = 0;
            for (int j = 1; j <= NT; ++j) { double p3 = p2; p2 = p1; p1 = ((2 * j - 1) * z * p2 - (j - 1) * p3) / j; }
            pp = NT * (z * p1 - p2) / (z * z - 1);
            double z1 = z;
            z = z1 - p1 / pp;
            if (std::abs(z - z1) < 1e-15) break;
        }
        x[i] = z;
        w[i] = 2 / ((1 - z * z) * pp * pp);
    }
    double ang = 0;
    for (int i = 0; i < NT; ++i)
        for (int j = 0; j < NP; ++j) {
            double ph = 2 * kPi * (j + 0.5) / NP, st = std::sqrt(1 - x[i] * x[i]);
            double y = realYlm(o.l, o.m, {st * std::cos(ph), st * std::sin(ph), x[i]});
            ang += w[i] * (2 * kPi / NP) * y * y;
        }
    return radial * ang;
}

double slaterZeff(int z, int* nOut, int* lOut) {
    // Aufbau filling for neutral atoms; returns Zeff for the outermost (highest n, then highest l group) electron.
    struct Sub { int n, l, cap; };
    const Sub order[] = {{1, 0, 2}, {2, 0, 2}, {2, 1, 6}, {3, 0, 2}, {3, 1, 6}, {4, 0, 2}, {3, 2, 10}, {4, 1, 6}, {5, 0, 2},
                         {4, 2, 10}, {5, 1, 6}, {6, 0, 2}, {4, 3, 14}, {5, 2, 10}, {6, 1, 6}, {7, 0, 2}, {5, 3, 14}, {6, 2, 10}, {7, 1, 6}};
    std::vector<std::pair<Sub, int>> occ;
    int left = z;
    for (const Sub& s : order) {
        if (left <= 0) break;
        int e = std::min(left, s.cap);
        occ.push_back({s, e});
        left -= e;
    }
    if (occ.empty()) return 1.0;
    // outermost: highest n; prefer p over s in same shell (both share Slater group ns,np)
    auto last = occ.back();
    int n = last.first.n, l = last.first.l;
    for (auto& [s, e] : occ) if (s.n > n || (s.n == n && s.l > l && s.l <= 1)) { n = s.n; l = s.l; }
    double S = 0;
    bool sp = l <= 1;
    for (auto& [s, e] : occ) {
        int cnt = e;
        bool same = sp ? (s.n == n && s.l <= 1) : (s.n == n && s.l == l);
        if (same) cnt -= (s.n == n && s.l == l) ? 1 : 0;
        if (same) S += cnt * (n == 1 ? 0.30 : 0.35);
        else if (sp) {
            if (s.n == n - 1) S += cnt * 0.85;
            else if (s.n < n - 1) S += cnt * 1.00;
            else if (s.n == n && s.l >= 2) S += cnt * 0.0;  // nd/nf higher than ns,np are not shielding
        } else {
            if (s.n < n || (s.n == n && s.l < l)) S += cnt * 1.00;
        }
    }
    if (nOut) *nOut = n;
    if (lOut) *lOut = l;
    return std::max(1.0, z - S);
}

} // namespace forma
