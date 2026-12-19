#include "Volume.h"
#include <QTextStream>
#include <QtConcurrent/QtConcurrentMap>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <unordered_map>

namespace forma {

double VolumeGrid::sample(const Vec3& p) const {
    if (n[0] < 2 || n[1] < 2 || n[2] < 2) return 0;
    Mat3 A = Mat3::fromColumns(axis[0], axis[1], axis[2]);
    Vec3 f = A.inverse() * (p - origin);
    if (f.x < 0 || f.y < 0 || f.z < 0 || f.x > n[0] - 1 || f.y > n[1] - 1 || f.z > n[2] - 1) return 0;
    int i = std::min(int(f.x), n[0] - 2), j = std::min(int(f.y), n[1] - 2), k = std::min(int(f.z), n[2] - 2);
    double u = f.x - i, v = f.y - j, w = f.z - k;
    double c = 0;
    for (int d = 0; d < 8; ++d) {
        int di = d & 1, dj = (d >> 1) & 1, dk = (d >> 2) & 1;
        double wt = (di ? u : 1 - u) * (dj ? v : 1 - v) * (dk ? w : 1 - w);
        c += wt * at(i + di, j + dj, k + dk);
    }
    return c;
}

Box3 VolumeGrid::bounds() const {
    Box3 b;
    for (int c = 0; c < 8; ++c) b.add(position((c & 1) ? n[0] - 1 : 0, (c & 2) ? n[1] - 1 : 0, (c & 4) ? n[2] - 1 : 0));
    return b;
}

void VolumeGrid::updateRange() {
    if (values.empty()) { minValue = maxValue = 0; return; }
    auto [mn, mx] = std::minmax_element(values.begin(), values.end());
    minValue = *mn;
    maxValue = *mx;
}

CubeReadResult readCube(const QByteArray& data, size_t maxValues) {
    CubeReadResult r;
    if (data.size() > (qint64(1) << 31)) { r.error = QStringLiteral("Cube file larger than 2 GB is not supported"); return r; }
    QList<QByteArray> lines = data.split('\n');
    if (lines.size() < 7) { r.error = QStringLiteral("Not a Gaussian Cube file: header is incomplete"); return r; }
    auto g = std::make_shared<VolumeGrid>();
    g->title = QString::fromUtf8(lines[0]).trimmed();
    g->comment = QString::fromUtf8(lines[1]).trimmed();
    auto nums = [](const QByteArray& l) {
        std::vector<double> v;
        for (const QByteArray& t : l.simplified().split(' ')) {
            bool ok = false;
            double d = t.toDouble(&ok);
            if (ok) v.push_back(d);
        }
        return v;
    };
    auto h = nums(lines[2]);
    if (h.size() < 4) { r.error = QStringLiteral("Cube line 3 must contain atom count and origin"); return r; }
    int natoms = int(h[0]);
    bool hasMo = natoms < 0;
    natoms = std::abs(natoms);
    if (natoms > 100000) { r.error = QStringLiteral("Implausible atom count in Cube header"); return r; }
    bool angstrom = false;
    double vox[3][4];
    for (int a = 0; a < 3; ++a) {
        auto v = nums(lines[3 + a]);
        if (v.size() < 4) { r.error = QStringLiteral("Cube axis line %1 is malformed").arg(a + 1); return r; }
        for (int t = 0; t < 4; ++t) vox[a][t] = v[t];
        if (v[0] < 0) angstrom = true;
        g->n[a] = std::abs(int(v[0]));
        if (g->n[a] < 2 || g->n[a] > 4096) { r.error = QStringLiteral("Cube grid dimension %1 is out of range").arg(g->n[a]); return r; }
    }
    size_t total = size_t(g->n[0]) * g->n[1] * g->n[2];
    if (total > maxValues) {
        r.error = QStringLiteral("Cube grid has %1 samples (%2 MB); the limit is %3 samples").arg(total).arg(total * 4 / (1 << 20)).arg(maxValues);
        return r;
    }
    double s = angstrom ? 1.0 : kBohrInAngstrom;
    g->sourceUnit = angstrom ? LengthUnit::Angstrom : LengthUnit::Bohr;
    g->origin = Vec3{h[1], h[2], h[3]} * s;
    for (int a = 0; a < 3; ++a) g->axis[a] = Vec3{vox[a][1], vox[a][2], vox[a][3]} * s;
    int line = 6;
    for (int a = 0; a < natoms; ++a, ++line) {
        if (line >= lines.size()) { r.error = QStringLiteral("Cube atom list is truncated"); return r; }
        auto v = nums(lines[line]);
        if (v.size() < 5) { r.error = QStringLiteral("Cube atom line %1 is malformed").arg(a + 1); return r; }
        g->atoms.push_back({int(v[0]), v[1], Vec3{v[2], v[3], v[4]} * s});
    }
    if (hasMo) {
        r.warnings << QStringLiteral("Cube contains orbital index header; first data set read");
        ++line;
    }
    g->values.reserve(total);
    for (; line < lines.size() && g->values.size() < total; ++line) {
        const QByteArray& l = lines[line];
        const char* p = l.constData();
        const char* end = p + l.size();
        while (p < end && g->values.size() < total) {
            while (p < end && (*p == ' ' || *p == '\t' || *p == '\r')) ++p;
            if (p >= end) break;
            char* q = nullptr;
            float v = std::strtof(p, &q);
            if (q == p) { r.error = QStringLiteral("Non-numeric data in Cube volume at line %1").arg(line + 1); return r; }
            g->values.push_back(v);
            p = q;
        }
    }
    if (g->values.size() != total) {
        r.error = QStringLiteral("Cube volume has %1 of %2 expected values").arg(g->values.size()).arg(total);
        return r;
    }
    g->updateRange();
    g->valueUnit = QStringLiteral("as stored in file");
    r.grid = g;
    return r;
}

QByteArray writeCube(const VolumeGrid& g) {
    QByteArray out;
    QTextStream ts(&out);
    ts << (g.title.isEmpty() ? QStringLiteral("FORMA volume") : g.title) << "\n";
    ts << (g.comment.isEmpty() ? QStringLiteral("Written by FORMA; lengths in bohr") : g.comment) << "\n";
    const double s = kAngstromInBohr;
    ts.setRealNumberNotation(QTextStream::FixedNotation);
    ts.setRealNumberPrecision(6);
    ts << qSetFieldWidth(5) << int(g.atoms.size()) << qSetFieldWidth(12) << g.origin.x * s << g.origin.y * s << g.origin.z * s << qSetFieldWidth(0) << "\n";
    for (int a = 0; a < 3; ++a)
        ts << qSetFieldWidth(5) << g.n[a] << qSetFieldWidth(12) << g.axis[a].x * s << g.axis[a].y * s << g.axis[a].z * s << qSetFieldWidth(0) << "\n";
    for (const VolumeAtom& at : g.atoms)
        ts << qSetFieldWidth(5) << at.z << qSetFieldWidth(12) << at.charge << at.pos.x * s << at.pos.y * s << at.pos.z * s << qSetFieldWidth(0) << "\n";
    ts.setRealNumberNotation(QTextStream::ScientificNotation);
    ts.setRealNumberPrecision(5);
    for (int i = 0; i < g.n[0]; ++i)
        for (int j = 0; j < g.n[1]; ++j) {
            for (int k = 0; k < g.n[2]; ++k) {
                ts << qSetFieldWidth(13) << g.at(i, j, k) << qSetFieldWidth(0);
                if (k % 6 == 5) ts << "\n";
            }
            if (g.n[2] % 6) ts << "\n";
        }
    ts.flush();
    return out;
}

Mesh extractIsosurface(const VolumeGrid& g, float iso) {
    Mesh m;
    if (g.n[0] < 2 || g.n[1] < 2 || g.n[2] < 2) return m;
    // Six tetrahedra per cube sharing the main diagonal 0–7.
    static const int tets[6][4] = {{0, 1, 3, 7}, {0, 3, 2, 7}, {0, 2, 6, 7}, {0, 6, 4, 7}, {0, 4, 5, 7}, {0, 5, 1, 7}};
    auto cornerIdx = [&](int i, int j, int k, int c) { return std::array<int, 3>{i + (c & 1), j + ((c >> 1) & 1), k + ((c >> 2) & 1)}; };
    std::unordered_map<uint64_t, uint32_t> edgeVert;
    auto gridKey = [&](const std::array<int, 3>& p) { return (uint64_t(p[0]) * g.n[1] + p[1]) * g.n[2] + p[2]; };
    auto gradient = [&](const Vec3& f) {
        // central differences in index space, converted to Cartesian via inverse axes
        auto val = [&](double i, double j, double k) {
            int ii = std::clamp(int(std::round(i)), 0, g.n[0] - 1), jj = std::clamp(int(std::round(j)), 0, g.n[1] - 1),
                kk = std::clamp(int(std::round(k)), 0, g.n[2] - 1);
            return double(g.at(ii, jj, kk));
        };
        Vec3 d{val(f.x + 1, f.y, f.z) - val(f.x - 1, f.y, f.z), val(f.x, f.y + 1, f.z) - val(f.x, f.y - 1, f.z),
               val(f.x, f.y, f.z + 1) - val(f.x, f.y, f.z - 1)};
        Mat3 A = Mat3::fromColumns(g.axis[0], g.axis[1], g.axis[2]);
        return A.inverse().transposed() * d;
    };
    auto vertex = [&](const std::array<int, 3>& a, const std::array<int, 3>& b) -> uint32_t {
        uint64_t ka = gridKey(a), kb = gridKey(b);
        if (ka > kb) std::swap(ka, kb);
        uint64_t key = ka * uint64_t(g.values.size()) + kb;  // exact edge key
        auto it = edgeVert.find(key);
        if (it != edgeVert.end()) return it->second;
        float va = g.at(a[0], a[1], a[2]), vb = g.at(b[0], b[1], b[2]);
        double t = std::abs(vb - va) > 1e-30 ? (iso - va) / (vb - va) : 0.5;
        t = clampd(t, 0, 1);
        Vec3 f{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
        Vec3 p = g.position(f.x, f.y, f.z);
        Vec3 n = normalize(gradient(f));
        // positive lobe (inside v >= iso): outward points down the gradient;
        // negative lobe (inside v <= iso): outward points up the gradient.
        if (iso >= 0) n = -n;
        uint32_t idx = uint32_t(m.positions.size() / 3);
        m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
        m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
        edgeVert.emplace(key, idx);
        return idx;
    };
    for (int i = 0; i + 1 < g.n[0]; ++i)
        for (int j = 0; j + 1 < g.n[1]; ++j)
            for (int k = 0; k + 1 < g.n[2]; ++k) {
                float cv[8];
                bool any = false, all = true;
                for (int c = 0; c < 8; ++c) {
                    auto p = cornerIdx(i, j, k, c);
                    cv[c] = g.at(p[0], p[1], p[2]);
                    bool in = iso >= 0 ? cv[c] >= iso : cv[c] <= iso;
                    any |= in;
                    all &= in;
                }
                if (!any || all) continue;
                for (auto& t : tets) {
                    int inside[4], outside[4], ni = 0, no = 0;
                    for (int v = 0; v < 4; ++v) {
                        bool in = iso >= 0 ? cv[t[v]] >= iso : cv[t[v]] <= iso;
                        (in ? inside[ni++] : outside[no++]) = t[v];
                    }
                    if (ni == 0 || ni == 4) continue;
                    auto P = [&](int c) { return cornerIdx(i, j, k, c); };
                    auto emitTri = [&](uint32_t a, uint32_t b, uint32_t c) {
                        // orient by normal of the first vertex
                        Vec3 pa{m.positions[a * 3], m.positions[a * 3 + 1], m.positions[a * 3 + 2]};
                        Vec3 pb{m.positions[b * 3], m.positions[b * 3 + 1], m.positions[b * 3 + 2]};
                        Vec3 pc{m.positions[c * 3], m.positions[c * 3 + 1], m.positions[c * 3 + 2]};
                        Vec3 na{m.normals[a * 3], m.normals[a * 3 + 1], m.normals[a * 3 + 2]};
                        if (dot(cross(pb - pa, pc - pa), na) < 0) std::swap(b, c);
                        if (a == b || b == c || a == c) return;
                        m.indices.insert(m.indices.end(), {a, b, c});
                    };
                    if (ni == 1) {
                        emitTri(vertex(P(inside[0]), P(outside[0])), vertex(P(inside[0]), P(outside[1])), vertex(P(inside[0]), P(outside[2])));
                    } else if (ni == 3) {
                        emitTri(vertex(P(outside[0]), P(inside[0])), vertex(P(outside[0]), P(inside[1])), vertex(P(outside[0]), P(inside[2])));
                    } else {
                        uint32_t a = vertex(P(inside[0]), P(outside[0]));
                        uint32_t b = vertex(P(inside[0]), P(outside[1]));
                        uint32_t c = vertex(P(inside[1]), P(outside[1]));
                        uint32_t d = vertex(P(inside[1]), P(outside[0]));
                        emitTri(a, b, c);
                        emitTri(a, c, d);
                    }
                }
            }
    return m;
}

std::shared_ptr<VolumeGrid> sampleFunctionGrid(const Vec3& lo, const Vec3& hi, int nx, int ny, int nz,
                                               const std::function<double(const Vec3&)>& fn) {
    auto g = std::make_shared<VolumeGrid>();
    g->n[0] = std::max(nx, 2); g->n[1] = std::max(ny, 2); g->n[2] = std::max(nz, 2);
    g->origin = lo;
    g->axis[0] = {(hi.x - lo.x) / (g->n[0] - 1), 0, 0};
    g->axis[1] = {0, (hi.y - lo.y) / (g->n[1] - 1), 0};
    g->axis[2] = {0, 0, (hi.z - lo.z) / (g->n[2] - 1)};
    g->values.assign(size_t(g->n[0]) * g->n[1] * g->n[2], 0.f);
    std::vector<int> slabs(g->n[0]);
    std::iota(slabs.begin(), slabs.end(), 0);
    QtConcurrent::blockingMap(slabs, [&](int i) {
        for (int j = 0; j < g->n[1]; ++j)
            for (int k = 0; k < g->n[2]; ++k) g->values[g->index(i, j, k)] = float(fn(g->position(i, j, k)));
    });
    g->updateRange();
    return g;
}

} // namespace forma
