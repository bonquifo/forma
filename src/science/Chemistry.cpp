#include "Chemistry.h"
#include "Geometry.h"
#include "Neighbors.h"
#include "core/Elements.h"
#include <algorithm>
#include <deque>
#include <set>
#include <unordered_set>

namespace forma {

QString atomIdText(AtomId id) { return QStringLiteral("A%1").arg(id, 3, 10, QLatin1Char('0')); }
QString atomDisplayName(const Atom& a) { return QStringLiteral("%1 (%2)").arg(elementSymbol(a.z), atomIdText(a.id)); }

void perceiveBonds(Structure& s, double tol) {
    s.bonds.clear();
    std::vector<Vec3> pos;
    pos.reserve(s.atoms.size());
    double maxCov = 0.5;
    for (const Atom& a : s.atoms) { pos.push_back(a.pos); maxCov = std::max(maxCov, element(a.z).covalent); }
    double cutoff = 2 * maxCov + tol;
    NeighborGrid grid(pos, cutoff);
    for (size_t i = 0; i < pos.size(); ++i) {
        grid.query(pos[i], cutoff, [&](int j, double d2) {
            if (j <= int(i)) return;
            double d = std::sqrt(d2);
            const Atom& ai = s.atoms[i];
            const Atom& aj = s.atoms[j];
            if (ai.z == 1 && aj.z == 1 && d > 0.9) return;  // avoid H–H pseudo-bonds in crowded regions
            double lim = element(ai.z).covalent + element(aj.z).covalent + tol;
            if (d > lim || d < 0.4) return;
            s.addBond(ai.id, aj.id, BondOrder::Single, true);
        });
    }
    s.connectivityInferred = true;
    s.finalize();
}

TorsionSide torsionMovingSide(const Structure& s, AtomId b, AtomId c) {
    TorsionSide r;
    int ib = s.indexOf(b), ic = s.indexOf(c);
    if (ib < 0 || ic < 0) { r.error = QStringLiteral("Torsion atoms are missing"); return r; }
    if (!s.findBond(b, c)) { r.error = QStringLiteral("Atoms %1 and %2 are not bonded; choose four consecutively bonded atoms").arg(atomIdText(b), atomIdText(c)); return r; }
    std::vector<char> seen(s.atoms.size(), 0);
    std::deque<int> q{ic};
    seen[ic] = 1;
    seen[ib] = 2;  // barrier
    while (!q.empty()) {
        int u = q.front();
        q.pop_front();
        for (int v : s.neighbors(u)) {
            if (u == ic && v == ib) continue;  // the rotatable bond itself
            if (v == ib) {
                r.error = QStringLiteral("Bond %1\u2013%2 is part of a ring. Rotating it would tear the ring apart, so the edit is blocked. Choose an acyclic single bond.")
                              .arg(atomIdText(b), atomIdText(c));
                return r;
            }
            if (!seen[v]) { seen[v] = 1; q.push_back(v); }
        }
    }
    for (size_t i = 0; i < seen.size(); ++i) if (seen[i] == 1) r.moving.push_back(int(i));
    r.ok = true;
    return r;
}

TorsionEdit setDihedral(const Structure& s, AtomId a, AtomId b, AtomId c, AtomId d, double target) {
    TorsionEdit e;
    const Atom *pa = s.atom(a), *pb = s.atom(b), *pc = s.atom(c), *pd = s.atom(d);
    if (!pa || !pb || !pc || !pd) { e.error = QStringLiteral("One of the four torsion atoms no longer exists"); return e; }
    std::set<AtomId> uniq{a, b, c, d};
    if (uniq.size() != 4) { e.error = QStringLiteral("A torsion needs four distinct atoms"); return e; }
    if (!s.findBond(a, b) || !s.findBond(c, d)) {
        e.error = QStringLiteral("Atoms must be bonded in sequence (A1\u2013A2\u2013A3\u2013A4)");
        return e;
    }
    MeasureResult m = measureDihedral(pa->pos, pb->pos, pc->pos, pd->pos);
    if (!m.ok) { e.error = m.error; return e; }
    TorsionSide side = torsionMovingSide(s, b, c);
    if (!side.ok) { e.error = side.error; return e; }
    if (std::find(side.moving.begin(), side.moving.end(), s.indexOf(a)) != side.moving.end()) {
        e.error = QStringLiteral("Atom 1 lies on the rotating side; the torsion definition is inconsistent");
        return e;
    }
    e.before = m.value;
    double delta = wrapDegrees(target - m.value);
    auto out = std::make_shared<Structure>(s);
    Vec3 axis = normalize(pc->pos - pb->pos);
    Vec3 pivot = pc->pos;
    // Rotating the c-side by +delta about b→c increases the IUPAC dihedral by +delta.
    Quat q = Quat::fromAxisAngle(axis, delta * kDeg);
    for (int idx : side.moving) {
        Atom& at = out->atoms[idx];
        at.pos = pivot + q.rotate(at.pos - pivot);
    }
    out->finalize();
    const Atom *na = out->atom(a), *nb = out->atom(b), *nc = out->atom(c), *nd = out->atom(d);
    MeasureResult after = measureDihedral(na->pos, nb->pos, nc->pos, nd->pos);
    e.after = after.value;
    e.result = out;
    e.ok = true;
    return e;
}

TorsionEdit setBondLength(const Structure& s, AtomId a, AtomId b, double len) {
    TorsionEdit e;
    if (!(len > 0.3 && len < 6.0)) { e.error = QStringLiteral("Bond length must be between 0.30 and 6.00 \u00C5"); return e; }
    TorsionSide side = torsionMovingSide(s, a, b);
    if (!side.ok) { e.error = side.error.replace(QStringLiteral("Rotating"), QStringLiteral("Stretching")); return e; }
    const Atom *pa = s.atom(a), *pb = s.atom(b);
    Vec3 dir = pb->pos - pa->pos;
    double cur = length(dir);
    if (cur < 1e-6) { e.error = QStringLiteral("Coincident atoms"); return e; }
    e.before = cur;
    Vec3 shift = normalize(dir) * (len - cur);
    auto out = std::make_shared<Structure>(s);
    for (int idx : side.moving) out->atoms[idx].pos += shift;
    out->finalize();
    e.after = len;
    e.result = out;
    e.ok = true;
    return e;
}

bool bondInRing(const Structure& s, AtomId a, AtomId b) {
    TorsionSide t = torsionMovingSide(s, a, b);
    return !t.ok && t.error.contains(QStringLiteral("ring"));
}

std::vector<std::vector<int>> findRings(const Structure& s, int maxSize) {
    std::set<std::vector<int>> uniq;
    for (const Bond& bd : s.bonds) {
        if (bd.periodic()) continue;
        int ia = s.indexOf(bd.a), ib = s.indexOf(bd.b);
        if (ia < 0 || ib < 0) continue;
        // BFS from ib to ia without using the bond → shortest cycle through this bond
        std::vector<int> prev(s.atoms.size(), -1), dist(s.atoms.size(), -1);
        std::deque<int> q{ib};
        dist[ib] = 0;
        while (!q.empty()) {
            int u = q.front();
            q.pop_front();
            if (u == ia) break;
            if (dist[u] >= maxSize) continue;
            for (int v : s.neighbors(u)) {
                if (u == ib && v == ia) continue;
                if (dist[v] < 0) { dist[v] = dist[u] + 1; prev[v] = u; q.push_back(v); }
            }
        }
        if (dist[ia] < 0 || dist[ia] + 1 > maxSize) continue;
        std::vector<int> cyc;
        for (int u = ia; u != -1; u = prev[u]) cyc.push_back(u);
        std::vector<int> key = cyc;
        std::sort(key.begin(), key.end());
        uniq.insert(key);
    }
    return {uniq.begin(), uniq.end()};
}

int bondValenceSum(const Structure& s, int i) {
    double sum = 0;
    for (int bi : s.incidentBonds(i)) sum += bondOrderValue(s.bonds[bi].order);
    if (s.atoms[i].numExplicitH > 0) sum += s.atoms[i].numExplicitH;
    return int(std::lround(std::floor(sum + 0.5)));
}

static std::vector<int> valenceList(int z, int charge) {
    // Neutral allowed valences, adjusted for charge by isoelectronic shift.
    auto shift = [&](int zz) { return zz; };
    (void)shift;
    switch (z) {
    case 1: return charge == 0 ? std::vector<int>{1} : std::vector<int>{0};
    case 5: return charge == -1 ? std::vector<int>{4} : std::vector<int>{3};
    case 6: return charge == 0 ? std::vector<int>{4} : std::vector<int>{3};
    case 7: return charge == 1 ? std::vector<int>{4} : (charge == -1 ? std::vector<int>{2} : std::vector<int>{3});
    case 8: return charge == 1 ? std::vector<int>{3} : (charge == -1 ? std::vector<int>{1} : std::vector<int>{2});
    case 9: case 17: case 35: return charge == 0 ? std::vector<int>{1} : std::vector<int>{0};
    case 53: return charge == 0 ? std::vector<int>{1, 3, 5, 7} : std::vector<int>{0, 2};
    case 14: return {4};
    case 15: return charge == 1 ? std::vector<int>{4} : std::vector<int>{3, 5};
    case 16: return charge == 1 ? std::vector<int>{3} : (charge == -1 ? std::vector<int>{1} : std::vector<int>{2, 4, 6});
    case 34: return {2, 4, 6};
    case 33: return {3, 5};
    default: return {};
    }
}

QStringList allowedValences(int z, int charge) {
    QStringList out;
    for (int v : valenceList(z, charge)) out << QString::number(v);
    return out;
}

std::vector<ChemIssue> validateValence(const Structure& s) {
    std::vector<ChemIssue> out;
    if (s.kind == StructureKind::Crystal) return out;  // ionic/metallic coordination is not valence-checked
    for (int i = 0; i < int(s.atoms.size()); ++i) {
        const Atom& a = s.atoms[i];
        std::vector<int> allowed = valenceList(a.z, a.charge);
        if (allowed.empty()) continue;
        int v = bondValenceSum(s, i);
        int maxv = *std::max_element(allowed.begin(), allowed.end());
        if (v > maxv) {
            ChemIssue c;
            c.kind = ChemIssue::Valence;
            c.blocking = true;
            c.atoms = {a.id};
            c.text = QStringLiteral("%1 has %2 bond orders; at most %3 is allowed for charge %4")
                         .arg(atomDisplayName(a)).arg(v).arg(maxv).arg(a.charge);
            out.push_back(c);
        } else if (std::find(allowed.begin(), allowed.end(), v) == allowed.end() && v < allowed.front() && !s.connectivityInferred) {
            ChemIssue c;
            c.kind = ChemIssue::Valence;
            c.atoms = {a.id};
            c.text = QStringLiteral("%1 is under-coordinated (valence %2; expected %3) \u2014 radical or missing hydrogens")
                         .arg(atomDisplayName(a)).arg(v).arg(allowed.front());
            out.push_back(c);
        }
    }
    return out;
}

std::vector<ChemIssue> findClashes(const Structure& s, double scale, int maxReports) {
    std::vector<ChemIssue> out;
    std::vector<Vec3> pos;
    for (const Atom& a : s.atoms) pos.push_back(a.pos);
    NeighborGrid grid(pos, 3.5);
    for (int i = 0; i < int(s.atoms.size()) && int(out.size()) < maxReports; ++i) {
        std::unordered_set<int> near;
        for (int j : s.neighbors(i)) { near.insert(j); for (int k : s.neighbors(j)) near.insert(k); }
        grid.query(pos[i], 3.5, [&](int j, double d2) {
            if (j <= i || int(out.size()) >= maxReports) return;
            double d = std::sqrt(d2);
            const Atom &a = s.atoms[i], &b = s.atoms[j];
            // coincident atoms are always an error, bonded or not
            if (d < 0.2) {
                out.push_back({ChemIssue::Coincident, QStringLiteral("%1 and %2 coincide (%3 \u00C5)").arg(atomDisplayName(a), atomDisplayName(b)).arg(d, 0, 'f', 3), {a.id, b.id}, true});
                return;
            }
            if (near.count(j)) return;  // 1-2 and 1-3 pairs are expected to be close
            double lim = scale * (element(a.z).vdw + element(b.z).vdw);
            if (d < lim)
                out.push_back({ChemIssue::Clash, QStringLiteral("Clash: %1 \u2194 %2 at %3 \u00C5 (limit %4 \u00C5)").arg(atomDisplayName(a), atomDisplayName(b)).arg(d, 0, 'f', 2).arg(lim, 0, 'f', 2), {a.id, b.id}, false});
        });
    }
    return out;
}

std::vector<ChemIssue> validateStructure(const Structure& s) {
    auto v = validateValence(s);
    auto c = findClashes(s);
    v.insert(v.end(), c.begin(), c.end());
    return v;
}

std::shared_ptr<Structure> addHydrogensGeometric(const Structure& s, const std::vector<AtomId>& only, int* added) {
    auto out = std::make_shared<Structure>(s);
    std::unordered_set<AtomId> filter(only.begin(), only.end());
    int count = 0;
    std::vector<Atom> heavy = s.atoms;
    for (int i = 0; i < int(s.atoms.size()); ++i) {
        const Atom& a = s.atoms[i];
        if (a.z == 1 || (!filter.empty() && !filter.count(a.id))) continue;
        std::vector<int> allowed = valenceList(a.z, a.charge);
        if (allowed.empty()) continue;
        int v = bondValenceSum(s, i);
        int missing = allowed.front() - v;
        if (missing <= 0) continue;
        std::vector<Vec3> dirs;
        for (int j : s.neighbors(i)) dirs.push_back(normalize(s.atoms[j].pos - a.pos));
        int total = int(dirs.size()) + missing;
        bool sp2 = false;
        for (int bi : s.incidentBonds(i)) if (s.bonds[bi].order == BondOrder::Double || s.bonds[bi].order == BondOrder::Aromatic) sp2 = true;
        double bondLen = element(a.z).covalent + element(1).covalent - 0.02;
        std::vector<Vec3> newDirs;
        if (dirs.empty()) {
            const Vec3 tet[4] = {{1, 1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, 1}};
            for (int k = 0; k < missing && k < 4; ++k) newDirs.push_back(normalize(tet[k]));
        } else {
            Vec3 sum;
            for (const Vec3& d : dirs) sum += d;
            Vec3 away = length(sum) > 1e-6 ? normalize(-sum) : anyPerpendicular(dirs[0]);
            if (missing == 1 && (total == 4 || total == 3 || total == 2)) {
                if (dirs.size() == 1 && total == 4) {
                    Vec3 p = anyPerpendicular(dirs[0]);
                    newDirs.push_back(normalize(dirs[0] * -0.334 + p * 0.943));
                } else {
                    newDirs.push_back(away);
                }
            } else {
                Vec3 base = dirs.size() == 1 ? -dirs[0] : away;
                Vec3 p = anyPerpendicular(base);
                double tilt = sp2 ? 60.0 : 70.5;  // tetrahedral 109.5° → 70.5° from the axis
                for (int k = 0; k < missing; ++k) {
                    double phi = 360.0 * k / missing;
                    Quat q = Quat::fromAxisAngle(base, phi * kDeg);
                    Vec3 dir = normalize(base * std::cos(tilt * kDeg) + q.rotate(p) * std::sin(tilt * kDeg));
                    if (dirs.size() == 1) newDirs.push_back(dir);
                    else newDirs.push_back(normalize(away + q.rotate(p) * 0.6));
                }
            }
        }
        for (const Vec3& d : newDirs) {
            Atom h;
            h.z = 1;
            h.pos = a.pos + d * bondLen;
            h.label = QStringLiteral("H");
            AtomId hid = out->addAtom(h);
            out->addBond(a.id, hid, BondOrder::Single, true);
            ++count;
        }
    }
    out->finalize();
    if (count) out->warnings << QStringLiteral("%1 hydrogens placed geometrically (idealised directions; relax to refine)").arg(count);
    if (added) *added = count;
    return out;
}

std::shared_ptr<Structure> removeHydrogens(const Structure& s, const std::vector<AtomId>& only, int* removed) {
    std::unordered_set<AtomId> filter(only.begin(), only.end());
    std::vector<AtomId> rm;
    for (int i = 0; i < int(s.atoms.size()); ++i) {
        const Atom& a = s.atoms[i];
        if (a.z != 1) continue;
        bool attachedToSel = filter.empty();
        for (int j : s.neighbors(i)) if (filter.count(s.atoms[j].id)) attachedToSel = true;
        if (filter.count(a.id)) attachedToSel = true;
        if (attachedToSel) rm.push_back(a.id);
    }
    auto out = std::make_shared<Structure>(s);
    out->removeAtoms(rm);
    if (removed) *removed = int(rm.size());
    return out;
}

} // namespace forma
