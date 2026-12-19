#include "Lattice.h"
#include <numeric>

namespace forma {

QString Miller::text() const {
    auto one = [](int v) { return QString::number(v); };
    if (std::abs(h) < 10 && std::abs(k) < 10 && std::abs(l) < 10 && h >= 0 && k >= 0 && l >= 0)
        return QStringLiteral("(%1%2%3)").arg(one(h), one(k), one(l));
    return QStringLiteral("(%1 %2 %3)").arg(one(h), one(k), one(l));
}

int gcd3(int a, int b, int c) { return std::gcd(std::gcd(std::abs(a), std::abs(b)), std::abs(c)); }

bool Lattice::validParams(const CellParams& p, QString* why) {
    auto fail = [&](const char* m) { if (why) *why = QString::fromUtf8(m); return false; };
    if (!(p.a > 0 && p.b > 0 && p.c > 0)) return fail("Cell lengths must be positive.");
    if (p.a > 1e4 || p.b > 1e4 || p.c > 1e4) return fail("Cell lengths above 10 000 \u00C5 are not supported.");
    for (double ang : {p.alpha, p.beta, p.gamma})
        if (!(ang > 0 && ang < 180)) return fail("Cell angles must lie strictly between 0\u00B0 and 180\u00B0.");
    if (p.alpha >= p.beta + p.gamma || p.beta >= p.alpha + p.gamma || p.gamma >= p.alpha + p.beta ||
        p.alpha + p.beta + p.gamma >= 360)
        return fail("These cell angles cannot form a parallelepiped.");
    double ca = std::cos(p.alpha * kDeg), cb = std::cos(p.beta * kDeg), cg = std::cos(p.gamma * kDeg);
    double v2 = 1 - ca * ca - cb * cb - cg * cg + 2 * ca * cb * cg;
    if (v2 <= 1e-12) return fail("Degenerate cell (zero volume).");
    return true;
}

bool Lattice::set(const CellParams& p) {
    if (!validParams(p)) return false;
    m_params = p;
    double ca = std::cos(p.alpha * kDeg), cb = std::cos(p.beta * kDeg), cg = std::cos(p.gamma * kDeg);
    double sg = std::sin(p.gamma * kDeg);
    Vec3 a{p.a, 0, 0};
    Vec3 b{p.b * cg, p.b * sg, 0};
    double cx = p.c * cb;
    double cy = p.c * (ca - cb * cg) / sg;
    double cz = std::sqrt(std::max(0.0, p.c * p.c - cx * cx - cy * cy));
    Vec3 c{cx, cy, cz};
    // Clean round-off for orthogonal axes so exact values survive (e.g. cos 90° ≠ 0 in floating point).
    auto clean = [](Vec3 v, double s) {
        for (int i = 0; i < 3; ++i) if (std::abs(v[i]) < 1e-12 * s) v[i] = 0;
        return v;
    };
    m_direct = Mat3::fromColumns(clean(a, p.a), clean(b, p.b), clean(c, p.c));
    m_inv = m_direct.inverse();
    // Reciprocal basis vectors are the rows of the inverse direct matrix.
    m_recip = Mat3::fromColumns(m_inv.row(0), m_inv.row(1), m_inv.row(2));
    double minAng = std::min({p.alpha, p.beta, p.gamma}), maxAng = std::max({p.alpha, p.beta, p.gamma});
    double aspect = std::max({p.a, p.b, p.c}) / std::min({p.a, p.b, p.c});
    m_imageRange = (minAng < 60 || maxAng > 120 || aspect > 3) ? 2 : 1;
    return true;
}

Lattice Lattice::fromVectors(const Vec3& a, const Vec3& b, const Vec3& c) {
    CellParams p;
    p.a = length(a); p.b = length(b); p.c = length(c);
    p.alpha = std::acos(clampd(dot(b, c) / (p.b * p.c), -1, 1)) / kDeg;
    p.beta = std::acos(clampd(dot(a, c) / (p.a * p.c), -1, 1)) / kDeg;
    p.gamma = std::acos(clampd(dot(a, b) / (p.a * p.b), -1, 1)) / kDeg;
    Lattice l;
    if (!validParams(p)) return l;
    // Keep the caller's exact vectors (no re-orientation) so coordinates stay identical.
    l.m_params = p;
    l.m_direct = Mat3::fromColumns(a, b, c);
    l.m_inv = l.m_direct.inverse();
    l.m_recip = Mat3::fromColumns(l.m_inv.row(0), l.m_inv.row(1), l.m_inv.row(2));
    l.m_imageRange = 2;
    return l;
}

bool Lattice::isOrthogonal(double tol) const {
    return std::abs(m_params.alpha - 90) < tol && std::abs(m_params.beta - 90) < tol && std::abs(m_params.gamma - 90) < tol;
}

Vec3 Lattice::reciprocalVector(const Miller& m) const {
    return m_recip.column(0) * double(m.h) + m_recip.column(1) * double(m.k) + m_recip.column(2) * double(m.l);
}

Vec3 Lattice::planeNormal(const Miller& m) const {
    if (m.isZero()) return {};
    return normalize(reciprocalVector(m));
}

double Lattice::dSpacing(const Miller& m) const {
    if (m.isZero()) return 0.0;
    double g = length(reciprocalVector(m));
    return g > 0 ? 1.0 / g : 0.0;
}

Vec3 Lattice::minimumImage(const Vec3& d) const {
    Vec3 f = toFractional(d);
    for (int i = 0; i < 3; ++i) f[i] -= std::round(f[i]);
    Vec3 best = toCartesian(f);
    double bestL = length2(best);
    const int r = m_imageRange;
    for (int i = -r; i <= r; ++i)
        for (int j = -r; j <= r; ++j)
            for (int k = -r; k <= r; ++k) {
                if (!i && !j && !k) continue;
                Vec3 c = toCartesian(f + Vec3{double(i), double(j), double(k)});
                double l2 = length2(c);
                if (l2 < bestL - 1e-14) { bestL = l2; best = c; }
            }
    return best;
}

Lattice Lattice::supercell(int na, int nb, int nc) const {
    return fromVectors(vectorA() * double(na), vectorB() * double(nb), vectorC() * double(nc));
}

} // namespace forma
