// Thread-safe cache of derived, expensive geometry (orbital grids, isosurfaces,
// probability samples, molecular surfaces, ribbons).  Entries are immutable and
// shared, keyed by the inputs that determine them.
#pragma once
#include "science/Orbital.h"
#include "science/Volume.h"
#include "core/Structure.h"
#include <QString>
#include <memory>

namespace forma {

struct OrbitalVolume {
    OrbitalGrid grid;                 // ψ in a0^-3/2, x fastest
    std::vector<float> normalized;    // ψ / maxAbs (for GPU upload)
    double halfAngstrom = 0;
};

namespace geomcache {
/// Default half-width (a0) of the sampled cube for an orbital.
double orbitalHalfWidth(int n, int l, double z, double extent);
std::shared_ptr<const OrbitalVolume> orbitalVolume(int n, int l, int m, double z, int samples, double halfA0);
/// Isosurface at |ψ| = iso for sign +1/-1 (Å, nucleus at origin).
std::shared_ptr<const Mesh> orbitalIsosurface(int n, int l, int m, double z, int samples, double halfA0, double iso, int sign);
std::shared_ptr<const ProbabilitySamples> orbitalSamples(int n, int l, int m, double z, int count, uint64_t seed);
std::shared_ptr<const Mesh> molecularSurface(const std::shared_ptr<const Structure>& s, QString* note);
std::shared_ptr<const Mesh> ribbon(const std::shared_ptr<const Structure>& s, QString* why);
std::shared_ptr<const Mesh> sphereMesh();   // unit icosphere (subdiv 3)
std::shared_ptr<const Mesh> coneMesh(double halfAngle, double length);  // double cone about +Z through origin
void clear();
} // namespace geomcache

} // namespace forma
