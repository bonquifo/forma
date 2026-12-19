#include "Picking.h"

namespace forma {

namespace {
bool raySphere(const Vec3& ro, const Vec3& rd, const Vec3& c, double r, double& t) {
    Vec3 oc = ro - c;
    double b = dot(oc, rd), cc = dot(oc, oc) - r * r, h = b * b - cc;
    if (h < 0) return false;
    h = std::sqrt(h);
    t = -b - h;
    if (t < 0) t = -b + h;
    return t >= 0;
}
bool rayCylinder(const Vec3& ro, const Vec3& rd, const Vec3& a, const Vec3& b, double r, double& t) {
    Vec3 ba = b - a, oc = ro - a;
    double baba = dot(ba, ba), bard = dot(ba, rd), baoc = dot(ba, oc);
    double k2 = baba - bard * bard, k1 = baba * dot(oc, rd) - baoc * bard, k0 = baba * dot(oc, oc) - baoc * baoc - r * r * baba;
    double h = k1 * k1 - k2 * k0;
    if (h < 0 || std::abs(k2) < 1e-12) return false;
    h = std::sqrt(h);
    double tt = (-k1 - h) / k2;
    double y = baoc + tt * bard;
    if (tt < 0 || y < 0 || y > baba) return false;
    t = tt;
    return true;
}
bool rayPolygon(const Vec3& ro, const Vec3& rd, const std::vector<Vec3>& poly, const Vec3& n, double& t) {
    double den = dot(n, rd);
    if (std::abs(den) < 1e-9 || poly.size() < 3) return false;
    t = dot(n, poly[0] - ro) / den;
    if (t < 0) return false;
    Vec3 p = ro + rd * t;
    for (size_t i = 0; i < poly.size(); ++i) {
        Vec3 e = poly[(i + 1) % poly.size()] - poly[i];
        if (dot(cross(e, p - poly[i]), n) < -1e-9) {
            // allow either winding
            for (size_t j = 0; j < poly.size(); ++j) {
                Vec3 f = poly[(j + 1) % poly.size()] - poly[j];
                if (dot(cross(f, p - poly[j]), n) > 1e-9) return false;
            }
            return true;
        }
    }
    return true;
}
} // namespace

Picker::Picker(SnapshotPtr snap) : m_snap(std::move(snap)) { build(); }

bool Picker::clipped(const Vec3& w) const {
    return m_snap->clipEnabled && dot(m_snap->clipNormal, w) > m_snap->clipD;
}

void Picker::build() {
    const auto& sp = m_snap->spheres;
    if (sp.empty()) return;
    Box3 b;
    double rmax = 0;
    for (const SphereInstance& s : sp) { b.add({s.x, s.y, s.z}, s.r); rmax = std::max(rmax, double(s.r)); }
    Vec3 size = b.size();
    double vol = std::max(1e-6, size.x * size.y * size.z);
    double cell = std::max(rmax * 2.0, std::cbrt(vol / std::max<size_t>(1, sp.size()) * 2.0));
    for (int t = 0; t < 3; ++t) m_n[t] = std::clamp(int(size[t] / cell) + 1, 1, 256);
    m_lo = b.lo;
    m_cell = {size.x / m_n[0] + 1e-9, size.y / m_n[1] + 1e-9, size.z / m_n[2] + 1e-9};
    const size_t ncell = size_t(m_n[0]) * m_n[1] * m_n[2];
    std::vector<uint32_t> count(ncell + 1, 0);
    auto cellRange = [&](const SphereInstance& s, int lo[3], int hi[3]) {
        for (int t = 0; t < 3; ++t) {
            double c = t == 0 ? s.x : t == 1 ? s.y : s.z;
            lo[t] = std::clamp(int((c - s.r - m_lo[t]) / m_cell[t]), 0, m_n[t] - 1);
            hi[t] = std::clamp(int((c + s.r - m_lo[t]) / m_cell[t]), 0, m_n[t] - 1);
        }
    };
    for (const SphereInstance& s : sp) {
        int lo[3], hi[3];
        cellRange(s, lo, hi);
        for (int i = lo[0]; i <= hi[0]; ++i)
            for (int j = lo[1]; j <= hi[1]; ++j)
                for (int k = lo[2]; k <= hi[2]; ++k) count[(size_t(i) * m_n[1] + j) * m_n[2] + k + 1]++;
    }
    for (size_t c = 1; c <= ncell; ++c) count[c] += count[c - 1];
    m_cellStart = count;
    m_items.assign(count[ncell], 0);
    std::vector<uint32_t> fill(count.begin(), count.end() - 1);
    for (uint32_t si = 0; si < sp.size(); ++si) {
        int lo[3], hi[3];
        cellRange(sp[si], lo, hi);
        for (int i = lo[0]; i <= hi[0]; ++i)
            for (int j = lo[1]; j <= hi[1]; ++j)
                for (int k = lo[2]; k <= hi[2]; ++k) m_items[fill[(size_t(i) * m_n[1] + j) * m_n[2] + k]++] = si;
    }
}

PickHit Picker::pick(const Ray& worldRay) const {
    PickHit best;
    best.t = 1e300;
    const SceneSnapshot& S = *m_snap;
    const Vec3 O = S.origin;
    const Vec3 ro = worldRay.origin - O, rd = worldRay.dir;
    // ---- spheres via grid DDA
    if (!S.spheres.empty() && !m_cellStart.empty()) {
        double t0 = 0, t1 = 1e300;
        for (int a = 0; a < 3; ++a) {
            double lo = m_lo[a], hi = m_lo[a] + m_cell[a] * m_n[a];
            if (std::abs(rd[a]) < 1e-15) { if (ro[a] < lo || ro[a] > hi) { t1 = -1; break; } continue; }
            double ta = (lo - ro[a]) / rd[a], tb = (hi - ro[a]) / rd[a];
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta);
            t1 = std::min(t1, tb);
        }
        if (t0 <= t1) {
            Vec3 p = ro + rd * (t0 + 1e-9);
            int c[3], step[3];
            double tMax[3], tDelta[3];
            for (int a = 0; a < 3; ++a) {
                c[a] = std::clamp(int((p[a] - m_lo[a]) / m_cell[a]), 0, m_n[a] - 1);
                step[a] = rd[a] > 0 ? 1 : -1;
                double next = m_lo[a] + (c[a] + (rd[a] > 0 ? 1 : 0)) * m_cell[a];
                tMax[a] = std::abs(rd[a]) > 1e-15 ? (next - ro[a]) / rd[a] : 1e300;
                tDelta[a] = std::abs(rd[a]) > 1e-15 ? m_cell[a] / std::abs(rd[a]) : 1e300;
            }
            for (int guard = 0; guard < 4096; ++guard) {
                size_t cell = (size_t(c[0]) * m_n[1] + c[1]) * m_n[2] + c[2];
                for (uint32_t k = m_cellStart[cell]; k < m_cellStart[cell + 1]; ++k) {
                    const SphereInstance& s = S.spheres[m_items[k]];
                    Vec3 cw{s.x, s.y, s.z};
                    if (!(s.flags & kFlagNoClip) && clipped(cw + O)) continue;
                    double t;
                    if (raySphere(ro, rd, cw, s.r, t) && t < best.t && s.pick < S.pickAtoms.size()) {
                        best.t = t;
                        best.object = S.pickAtoms[s.pick].first;
                        best.atom = S.pickAtoms[s.pick].second;
                        best.kind = best.atom == kNoAtom ? PickHit::Orbital : PickHit::Atom;
                    }
                }
                int a = tMax[0] < tMax[1] ? (tMax[0] < tMax[2] ? 0 : 2) : (tMax[1] < tMax[2] ? 1 : 2);
                if (best.t < tMax[a]) break;  // nearer hit than anything in later cells
                c[a] += step[a];
                if (c[a] < 0 || c[a] >= m_n[a]) break;
                tMax[a] += tDelta[a];
            }
        }
    }
    // ---- tubes (bonds)
    for (const TubeInstance& tb : S.tubes) {
        Vec3 a{tb.ax, tb.ay, tb.az}, b{tb.bx, tb.by, tb.bz};
        if (clipped(a + O) || clipped(b + O)) continue;
        double t;
        if (rayCylinder(ro, rd, a, b, tb.r * 1.15, t) && t < best.t && tb.pick < S.pickBonds.size()) {
            best.t = t;
            best.kind = PickHit::Bond;
            best.object = S.pickBonds[tb.pick].first;
            best.bond = S.pickBonds[tb.pick].second;
            best.atom = kNoAtom;
        }
    }
    // ---- planes (only if nothing solid is in front)
    for (const PlanePick& pp : S.planes) {
        double t;
        std::vector<Vec3> poly;
        for (const Vec3& v : pp.polygon) poly.push_back(v - O);
        if (rayPolygon(ro, rd, poly, pp.normal, t) && t < best.t) {
            best.t = t;
            best.kind = PickHit::Plane;
            best.object = pp.object;
            best.atom = kNoAtom;
        }
    }
    // ---- orbital volumes: first sample where |ψ| ≥ iso
    for (const VolumePick& vp : S.volumes) {
        const OrbitalGrid& g = vp.volume->grid;
        double h = vp.volume->halfAngstrom;
        double ta = 0, tbb = 1e300;
        bool hit = true;
        Vec3 c0 = Vec3{0, 0, 0} - O;
        for (int a = 0; a < 3; ++a) {
            if (std::abs(rd[a]) < 1e-15) { if (std::abs(ro[a] - c0[a]) > h) hit = false; continue; }
            double t1 = (c0[a] - h - ro[a]) / rd[a], t2 = (c0[a] + h - ro[a]) / rd[a];
            if (t1 > t2) std::swap(t1, t2);
            ta = std::max(ta, t1);
            tbb = std::min(tbb, t2);
        }
        if (!hit || ta > tbb) continue;
        double dt = 2 * h / g.n;
        for (double t = ta; t < tbb && t < best.t; t += dt) {
            Vec3 p = ro + rd * t - c0;
            int i = int((p.x / h * 0.5 + 0.5) * (g.n - 1) + 0.5), j = int((p.y / h * 0.5 + 0.5) * (g.n - 1) + 0.5), k = int((p.z / h * 0.5 + 0.5) * (g.n - 1) + 0.5);
            if (i < 0 || j < 0 || k < 0 || i >= g.n || j >= g.n || k >= g.n) continue;
            if (std::abs(g.psi[(size_t(k) * g.n + j) * g.n + i]) >= vp.iso) {
                best.t = t;
                best.kind = PickHit::Orbital;
                best.object = vp.object;
                best.atom = kNoAtom;
                break;
            }
        }
    }
    // ---- meshes: coarse vertex proxies
    if (best.kind == PickHit::None) {
        for (const MeshDraw& md : S.meshes) {
            if (!md.mesh || md.transparent || md.object == kNoObject) continue;
            const auto& P = md.mesh->positions;
            size_t stride = std::max<size_t>(3, (P.size() / 3 / 4000) * 3);
            for (size_t i = 0; i + 2 < P.size(); i += stride) {
                Vec3 v = Vec3{P[i], P[i + 1], P[i + 2]} * md.scale + md.translate - O;
                double t;
                if (raySphere(ro, rd, v, 0.35, t) && t < best.t) { best.t = t; best.kind = PickHit::Mesh; best.object = md.object; }
            }
        }
    }
    if (best.kind != PickHit::None) best.world = worldRay.origin + worldRay.dir * best.t;
    return best;
}

std::vector<std::pair<ObjectId, AtomId>> Picker::boxSelect(const QRectF& rect, const std::function<bool(const Vec3&, QPointF&)>& project) const {
    std::vector<std::pair<ObjectId, AtomId>> out;
    const SceneSnapshot& S = *m_snap;
    std::vector<char> seen(S.pickAtoms.size(), 0);
    for (const SphereInstance& s : S.spheres) {
        if (s.pick >= S.pickAtoms.size() || seen[s.pick]) continue;
        Vec3 w = Vec3{s.x, s.y, s.z} + S.origin;
        if (!(s.flags & kFlagNoClip) && clipped(w)) continue;
        QPointF px;
        if (!project(w, px) || !rect.contains(px)) continue;
        seen[s.pick] = 1;
        if (S.pickAtoms[s.pick].second != kNoAtom) out.push_back(S.pickAtoms[s.pick]);
    }
    return out;
}

} // namespace forma
