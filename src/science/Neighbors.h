// Uniform-grid spatial index for neighbour searches (open or periodic).
#pragma once
#include "core/Lattice.h"
#include "core/Math.h"
#include <functional>
#include <optional>
#include <vector>

namespace forma {

class NeighborGrid {
public:
    /// Open boundary grid over Cartesian points.
    NeighborGrid(const std::vector<Vec3>& pts, double cellSize);
    /// Visit all points within `radius` of p (excluding none). Callback gets (index, distance²).
    void query(const Vec3& p, double radius, const std::function<void(int, double)>& fn) const;
private:
    std::vector<Vec3> m_pts;
    Vec3 m_lo;
    double m_cell;
    int m_n[3];
    std::vector<int> m_start, m_items;
    int cellIndex(int i, int j, int k) const { return (k * m_n[1] + j) * m_n[0] + i; }
};

/// Periodic neighbour search in a (possibly skewed) cell; returns image offsets.
struct PeriodicNeighbor {
    int j;          // neighbour index
    int image[3];   // lattice translation applied to j
    double dist;
};
std::vector<std::vector<PeriodicNeighbor>> periodicNeighbors(const std::vector<Vec3>& cart, const Lattice& L, double cutoff);

} // namespace forma
