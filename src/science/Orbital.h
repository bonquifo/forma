// Hydrogen-like (one-electron) orbitals.
//
// Units: lengths in bohr (a0); ψ in a0^-3/2; |ψ|² in a0^-3.  The model is the
// exact non-relativistic solution for a single electron around a point nucleus
// of charge Z (Z = 1 for hydrogen).  Real orbitals use real spherical harmonics
// without the Condon–Shortley phase so that p_x ∝ +x, d_xy ∝ +xy, etc.
// m indexing (real): m > 0 → cos(mφ) type, m < 0 → sin(|m|φ) type, m = 0 → axial.
#pragma once
#include "core/Math.h"
#include <QString>
#include <cstdint>
#include <vector>

namespace forma {

struct OrbitalId {
    int n = 1, l = 0, m = 0;
    bool valid() const { return n >= 1 && n <= 7 && l >= 0 && l < n && m >= -l && m <= l; }
};
QString orbitalKey(const OrbitalId& o);      // "3d_xy", "2p_z", "4f_xyz"
QString orbitalLabel(const OrbitalId& o);    // "3d xy"
QString orbitalHtml(const OrbitalId& o);     // "3d<sub>xy</sub>"
bool orbitalFromKey(const QString& key, OrbitalId& out);
std::vector<OrbitalId> allowedOrbitals(int maxN = 4);
QString quantumRuleText(); // explanation of allowed combinations

double radialR(int n, int l, double r, double Z = 1.0);         // normalised: ∫ R² r² dr = 1
double realYlm(int l, int m, const Vec3& unitDir);               // orthonormal on the sphere
double psi(const OrbitalId& o, const Vec3& p, double Z = 1.0);   // ψ(x,y,z), a0^-3/2
inline double density(const OrbitalId& o, const Vec3& p, double Z = 1.0) { double v = psi(o, p, Z); return v * v; }

/// Radial node radii (a0), ascending; there are n − l − 1 of them.
std::vector<double> radialNodes(int n, int l, double Z = 1.0);

struct NodalSurface {
    enum Type { Plane, Cone, Sphere } type = Plane;
    Vec3 normal{0, 0, 1};   // plane normal, or cone axis
    double param = 0;       // cone half-angle (radians) or sphere radius (a0)
    QString description;
};
/// Angular nodal surfaces (planes / cones through the nucleus) plus radial spheres.
std::vector<NodalSurface> nodalSurfaces(const OrbitalId& o, double Z = 1.0);

/// Radius (a0) enclosing the given probability fraction (default 99.9%).
double enclosingRadius(int n, int l, double Z = 1.0, double fraction = 0.999);

/// Sampled ψ on a cubic grid centred at the nucleus.
struct OrbitalGrid {
    int n = 0;              // samples per axis
    double half = 0;        // half-width (a0)
    double step = 0;        // spacing (a0)
    std::vector<float> psi; // x fastest, then y, then z
    float maxAbs = 0;
    double integral = 0;    // Σ|ψ|² dV (should be ≈ 1 if the box encloses the orbital)
};
OrbitalGrid evaluateGrid(const OrbitalId& o, double Z, int samples, double half);

/// Reproducible independent samples of |ψ|²; sign of ψ in `sign` (+1 / −1).
struct ProbabilitySamples {
    std::vector<Vec3> pos;     // a0
    std::vector<int8_t> sign;
};
ProbabilitySamples sampleDensity(const OrbitalId& o, double Z, int count, uint64_t seed);

/// Numerical ∫|ψ|² dV via Gauss–Legendre radial × Lebedev-free product quadrature (high accuracy check).
double normalizationQuadrature(const OrbitalId& o, double Z = 1.0);

/// Slater's-rules effective nuclear charge for the outermost electron of a neutral atom (qualitative).
double slaterZeff(int z, int* nOut = nullptr, int* lOut = nullptr);

} // namespace forma
