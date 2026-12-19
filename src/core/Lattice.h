// Crystal lattice geometry (Å, degrees).  Standard orientation: a ∥ x,
// b in the xy plane, c completing a right-handed basis.
#pragma once
#include "Math.h"
#include <QString>

namespace forma {

struct CellParams {
    double a = 1, b = 1, c = 1;               // Å
    double alpha = 90, beta = 90, gamma = 90; // degrees
    bool operator==(const CellParams&) const = default;
};

struct Miller {
    int h = 1, k = 1, l = 1;
    bool isZero() const { return h == 0 && k == 0 && l == 0; }
    QString text() const;  // "(111)" or "(1 -1 0)" with overbars avoided for portability
    bool operator==(const Miller&) const = default;
};

class Lattice {
public:
    Lattice() { set(CellParams{}); }
    explicit Lattice(const CellParams& p) { set(p); }
    static Lattice fromVectors(const Vec3& a, const Vec3& b, const Vec3& c);
    /// Returns false (and leaves the lattice unchanged) for non-physical parameters.
    bool set(const CellParams& p);
    static bool validParams(const CellParams& p, QString* why = nullptr);

    const CellParams& params() const { return m_params; }
    const Mat3& direct() const { return m_direct; }          // columns a, b, c (Cartesian Å)
    const Mat3& reciprocal() const { return m_recip; }       // columns a*, b*, c* with a·a* = 1 (no 2π)
    Vec3 vectorA() const { return m_direct.column(0); }
    Vec3 vectorB() const { return m_direct.column(1); }
    Vec3 vectorC() const { return m_direct.column(2); }
    double volume() const { return std::abs(m_direct.determinant()); }
    bool isOrthogonal(double tol = 1e-9) const;

    Vec3 toCartesian(const Vec3& frac) const { return m_direct * frac; }
    Vec3 toFractional(const Vec3& cart) const { return m_inv * cart; }

    /// Reciprocal-lattice vector G = h a* + k b* + l c* (Å⁻¹, no 2π).
    Vec3 reciprocalVector(const Miller& m) const;
    /// Unit Cartesian normal of the (hkl) lattice planes. (0,0,0) → zero vector.
    Vec3 planeNormal(const Miller& m) const;
    /// Interplanar spacing d_hkl = 1/|G|. Returns 0 for (000).
    double dSpacing(const Miller& m) const;

    /// Shortest periodic image of a Cartesian displacement.
    Vec3 minimumImage(const Vec3& d) const;
    double minimumImageDistance(const Vec3& p, const Vec3& q) const { return length(minimumImage(q - p)); }

    Lattice supercell(int na, int nb, int nc) const;

private:
    CellParams m_params;
    Mat3 m_direct, m_inv, m_recip;
    int m_imageRange = 1;
};

/// Greatest common divisor helper used to reduce Miller indices.
int gcd3(int a, int b, int c);

} // namespace forma
