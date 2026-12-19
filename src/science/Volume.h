// Volumetric scalar data (Gaussian Cube and computed grids) and isosurfaces.
#pragma once
#include "core/Math.h"
#include "core/Units.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>

namespace forma {

struct VolumeAtom { int z; double charge; Vec3 pos; /* Å */ };

struct VolumeGrid {
    QString title, comment;
    Vec3 origin;                 // Å (canonical)
    Vec3 axis[3];                // Å per grid step along i, j, k
    int n[3] = {0, 0, 0};
    std::vector<float> values;   // i slowest, k fastest (Cube order): idx = (i*n1 + j)*n2 + k
    LengthUnit sourceUnit = LengthUnit::Bohr;
    QString valueUnit;           // e.g. "a0^-3/2" or "e/bohr^3"; empty if unknown
    std::vector<VolumeAtom> atoms;
    float minValue = 0, maxValue = 0;

    size_t index(int i, int j, int k) const { return (size_t(i) * n[1] + j) * n[2] + k; }
    float at(int i, int j, int k) const { return values[index(i, j, k)]; }
    Vec3 position(double i, double j, double k) const { return origin + axis[0] * i + axis[1] * j + axis[2] * k; }
    /// Trilinear interpolation at a Cartesian point (Å); 0 outside the grid.
    double sample(const Vec3& p) const;
    Box3 bounds() const;
    void updateRange();
};

struct CubeReadResult {
    std::shared_ptr<VolumeGrid> grid;
    QString error;
    QStringList warnings;
};
/// Bounded Gaussian Cube parser (rejects grids above `maxValues` samples).
CubeReadResult readCube(const QByteArray& data, size_t maxValues = size_t(1) << 28);
QByteArray writeCube(const VolumeGrid& g);

struct Mesh {
    std::vector<float> positions;  // xyz triplets (Å)
    std::vector<float> normals;    // xyz triplets
    std::vector<uint32_t> indices;
    size_t triangleCount() const { return indices.size() / 3; }
    bool empty() const { return indices.empty(); }
};
/// Isosurface at `iso` by marching tetrahedra with welded vertices and gradient normals.
/// `sign` = +1 for {v = iso}, -1 extracts {v = -iso} with normals facing outward.
Mesh extractIsosurface(const VolumeGrid& g, float iso);

/// Build a grid by sampling a scalar function on a regular box (Å).
std::shared_ptr<VolumeGrid> sampleFunctionGrid(const Vec3& lo, const Vec3& hi, int nx, int ny, int nz,
                                               const std::function<double(const Vec3&)>& fn);

} // namespace forma
