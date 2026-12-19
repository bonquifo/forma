#include "Neighbors.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace forma {

NeighborGrid::NeighborGrid(const std::vector<Vec3>& pts, double cellSize) : m_pts(pts), m_cell(std::max(cellSize, 1e-3)) {
    Box3 b;
    for (const Vec3& p : pts) b.add(p);
    if (!b.valid()) b.add(Vec3{});
    m_lo = b.lo;
    for (int a = 0; a < 3; ++a) m_n[a] = std::clamp(int(std::floor((b.hi[a] - b.lo[a]) / m_cell)) + 1, 1, 1024);
    size_t ncell = size_t(m_n[0]) * m_n[1] * m_n[2];
    std::vector<int> counts(ncell + 1, 0);
    std::vector<int> cellOf(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) {
        int c[3];
        for (int a = 0; a < 3; ++a) c[a] = std::clamp(int((pts[i][a] - m_lo[a]) / m_cell), 0, m_n[a] - 1);
        cellOf[i] = cellIndex(c[0], c[1], c[2]);
        counts[cellOf[i] + 1]++;
    }
    for (size_t i = 1; i <= ncell; ++i) counts[i] += counts[i - 1];
    m_start = counts;
    m_items.resize(pts.size());
    std::vector<int> fill(counts.begin(), counts.end() - 1);
    for (size_t i = 0; i < pts.size(); ++i) m_items[fill[cellOf[i]]++] = int(i);
}

void NeighborGrid::query(const Vec3& p, double radius, const std::function<void(int, double)>& fn) const {
    double r2 = radius * radius;
    int lo[3], hi[3];
    for (int a = 0; a < 3; ++a) {
        lo[a] = std::clamp(int(std::floor((p[a] - radius - m_lo[a]) / m_cell)), 0, m_n[a] - 1);
        hi[a] = std::clamp(int(std::floor((p[a] + radius - m_lo[a]) / m_cell)), 0, m_n[a] - 1);
    }
    for (int k = lo[2]; k <= hi[2]; ++k)
        for (int j = lo[1]; j <= hi[1]; ++j)
            for (int i = lo[0]; i <= hi[0]; ++i) {
                int c = cellIndex(i, j, k);
                for (int t = m_start[c]; t < m_start[c + 1]; ++t) {
                    int idx = m_items[t];
                    double d2 = length2(m_pts[idx] - p);
                    if (d2 <= r2) fn(idx, d2);
                }
            }
}

std::vector<std::vector<PeriodicNeighbor>> periodicNeighbors(const std::vector<Vec3>& cart, const Lattice& L, double cutoff) {
    const size_t n = cart.size();
    std::vector<std::vector<PeriodicNeighbor>> out(n);
    Miller faces[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double margin[3];
    int range[3];
    for (int a = 0; a < 3; ++a) {
        margin[a] = cutoff / L.dSpacing(faces[a]);           // cutoff as a fraction of the cell thickness
        range[a] = std::max(1, int(std::ceil(margin[a])));
    }
    // Wrap into the home cell; remember the integer shift so image offsets refer to the stored positions.
    std::vector<Vec3> wrapped(n);
    std::vector<std::array<int, 3>> shift(n);
    for (size_t i = 0; i < n; ++i) {
        Vec3 f = L.toFractional(cart[i]);
        for (int a = 0; a < 3; ++a) {
            double fl = std::floor(f[a] + 1e-12);
            shift[i][a] = int(fl);
            f[a] -= fl;
        }
        wrapped[i] = f;
    }
    struct Img { int src; int im[3]; };
    std::vector<Vec3> pts;
    std::vector<Img> meta;
    for (size_t i = 0; i < n; ++i)
        for (int a = -range[0]; a <= range[0]; ++a)
            for (int b = -range[1]; b <= range[1]; ++b)
                for (int c = -range[2]; c <= range[2]; ++c) {
                    Vec3 f = wrapped[i] + Vec3{double(a), double(b), double(c)};
                    bool keep = true;
                    for (int t = 0; t < 3; ++t)
                        if (f[t] < -margin[t] - 1e-9 || f[t] > 1.0 + margin[t] + 1e-9) { keep = false; break; }
                    if (!keep) continue;
                    pts.push_back(L.toCartesian(f));
                    meta.push_back({int(i), {a, b, c}});
                }
    NeighborGrid grid(pts, std::max(cutoff, 0.5));
    for (size_t i = 0; i < n; ++i) {
        Vec3 home = L.toCartesian(wrapped[i]);
        grid.query(home, cutoff, [&](int idx, double d2) {
            const Img& m = meta[idx];
            if (m.src == int(i) && !m.im[0] && !m.im[1] && !m.im[2]) return;
            if (d2 < 1e-12) return;  // coincident sites are reported elsewhere, never bonded
            PeriodicNeighbor pn;
            pn.j = m.src;
            for (int t = 0; t < 3; ++t) pn.image[t] = m.im[t] - shift[m.src][t] + shift[i][t];
            pn.dist = std::sqrt(d2);
            out[i].push_back(pn);
        });
    }
    return out;
}

} // namespace forma
