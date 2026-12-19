#include "Surface.h"
#include "core/Elements.h"
#include <map>

namespace forma {

Mesh gaussianSurface(const Structure& s, double spacing, double B, QString* note) {
    Mesh m;
    if (s.atoms.empty()) return m;
    Box3 b = s.bounds(4.0);
    Vec3 sz = b.size();
    spacing = std::max(spacing, std::cbrt(sz.x * sz.y * sz.z / 8.0e6));  // cap at ~8M samples
    int nx = int(sz.x / spacing) + 2, ny = int(sz.y / spacing) + 2, nz = int(sz.z / spacing) + 2;
    auto g = std::make_shared<VolumeGrid>();
    g->n[0] = nx; g->n[1] = ny; g->n[2] = nz;
    g->origin = b.lo;
    g->axis[0] = {spacing, 0, 0}; g->axis[1] = {0, spacing, 0}; g->axis[2] = {0, 0, spacing};
    g->values.assign(size_t(nx) * ny * nz, 0.f);
    for (const Atom& a : s.atoms) {
        double R = element(a.z).vdw;
        double cut = R * 2.2;
        int lo[3], hi[3];
        for (int t = 0; t < 3; ++t) {
            lo[t] = std::max(0, int((a.pos[t] - cut - b.lo[t]) / spacing));
            hi[t] = std::min(g->n[t] - 1, int((a.pos[t] + cut - b.lo[t]) / spacing) + 1);
        }
        for (int i = lo[0]; i <= hi[0]; ++i)
            for (int j = lo[1]; j <= hi[1]; ++j)
                for (int k = lo[2]; k <= hi[2]; ++k) {
                    Vec3 p = g->position(i, j, k);
                    double r2 = length2(p - a.pos) / (R * R);
                    g->values[g->index(i, j, k)] += float(std::exp(-B * (r2 - 1.0)));
                }
    }
    m = extractIsosurface(*g, 1.0f);
    if (note) *note = QStringLiteral("Gaussian molecular surface (blobbiness %1, grid %2 \u00C5): smooth approximation, not an analytical SES").arg(B).arg(spacing, 0, 'f', 2);
    return m;
}

namespace {
Vec3 catmull(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, double t) {
    double t2 = t * t, t3 = t2 * t;
    return (p1 * 2.0 + (p2 - p0) * t + (p0 * 2.0 - p1 * 5.0 + p2 * 4.0 - p3) * t2 + (p1 * 3.0 - p0 - p2 * 3.0 + p3) * t3) * 0.5;
}
} // namespace

Mesh proteinRibbon(const Structure& s, QString* why) {
    Mesh m;
    std::map<QString, std::vector<std::pair<int, int>>> chains;  // chain -> (resSeq, atom index of CA)
    std::map<std::pair<QString, int>, int> oxygen;
    for (int i = 0; i < int(s.atoms.size()); ++i) {
        const Atom& a = s.atoms[i];
        if (a.hetero) continue;
        if (a.atomName == QLatin1String("CA") && a.z == 6) chains[a.chain].push_back({a.resSeq, i});
        if (a.atomName == QLatin1String("O") && a.z == 8) oxygen[{a.chain, a.resSeq}] = i;
    }
    int usable = 0;
    for (auto& [chain, cas] : chains) {
        if (cas.size() < 4) continue;
        std::sort(cas.begin(), cas.end());
        ++usable;
        std::vector<Vec3> P, side;
        Vec3 prevSide;
        for (size_t k = 0; k < cas.size(); ++k) {
            Vec3 ca = s.atoms[cas[k].second].pos;
            P.push_back(ca);
            auto it = oxygen.find({chain, cas[k].first});
            Vec3 sd = it != oxygen.end() ? normalize(s.atoms[it->second].pos - ca) : Vec3{0, 0, 1};
            if (k > 0 && dot(sd, prevSide) < 0) sd = -sd;  // avoid ribbon flips
            prevSide = sd;
            side.push_back(sd);
        }
        const int sub = 8;
        std::vector<Vec3> C, S;
        for (size_t k = 0; k + 1 < P.size(); ++k) {
            Vec3 p0 = P[k ? k - 1 : 0], p1 = P[k], p2 = P[k + 1], p3 = P[std::min(k + 2, P.size() - 1)];
            for (int t = 0; t < sub; ++t) {
                double u = double(t) / sub;
                C.push_back(catmull(p0, p1, p2, p3, u));
                S.push_back(normalize(lerp(side[k], side[k + 1], u)));
            }
        }
        C.push_back(P.back());
        S.push_back(side.back());
        const double halfW = 0.8, halfT = 0.15;
        uint32_t base = uint32_t(m.positions.size() / 3);
        for (size_t k = 0; k < C.size(); ++k) {
            Vec3 tan = normalize(k + 1 < C.size() ? C[k + 1] - C[k] : C[k] - C[k - 1]);
            Vec3 w = normalize(S[k] - tan * dot(S[k], tan));
            if (length2(w) < 1e-9) w = anyPerpendicular(tan);
            Vec3 n = cross(tan, w);
            Vec3 corners[4] = {C[k] + w * halfW + n * halfT, C[k] - w * halfW + n * halfT, C[k] - w * halfW - n * halfT, C[k] + w * halfW - n * halfT};
            Vec3 normals[4] = {n, n, -n, -n};
            for (int q = 0; q < 4; ++q) {
                m.positions.insert(m.positions.end(), {float(corners[q].x), float(corners[q].y), float(corners[q].z)});
                m.normals.insert(m.normals.end(), {float(normals[q].x), float(normals[q].y), float(normals[q].z)});
            }
        }
        for (uint32_t k = 0; k + 1 < C.size(); ++k) {
            uint32_t a = base + k * 4, b = a + 4;
            const uint32_t quads[4][4] = {{a, a + 1, b + 1, b}, {a + 3, b + 3, b + 2, a + 2}, {a, b, b + 3, a + 3}, {a + 1, a + 2, b + 2, b + 1}};
            for (auto& q : quads) m.indices.insert(m.indices.end(), {q[0], q[1], q[2], q[0], q[2], q[3]});
        }
    }
    if (!usable && why) *why = QStringLiteral("Ribbon needs a protein chain with at least four C\u03B1 atoms (PDB atom name CA)");
    return m;
}

Mesh icosphere(int subdiv) {
    Mesh m;
    const double t = (1.0 + std::sqrt(5.0)) / 2.0;
    std::vector<Vec3> v = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    for (Vec3& p : v) p = normalize(p);
    std::vector<uint32_t> f = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
                               3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
    for (int s = 0; s < subdiv; ++s) {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> mid;
        auto midpoint = [&](uint32_t a, uint32_t b) {
            auto key = std::minmax(a, b);
            auto it = mid.find(key);
            if (it != mid.end()) return it->second;
            v.push_back(normalize((v[a] + v[b]) * 0.5));
            uint32_t idx = uint32_t(v.size() - 1);
            mid[key] = idx;
            return idx;
        };
        std::vector<uint32_t> nf;
        for (size_t i = 0; i < f.size(); i += 3) {
            uint32_t a = f[i], b = f[i + 1], c = f[i + 2];
            uint32_t ab = midpoint(a, b), bc = midpoint(b, c), ca = midpoint(c, a);
            nf.insert(nf.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }
        f = nf;
    }
    for (const Vec3& p : v) {
        m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
        m.normals.insert(m.normals.end(), {float(p.x), float(p.y), float(p.z)});
    }
    m.indices = f;
    return m;
}

} // namespace forma
