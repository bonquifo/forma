#include "Crystal.h"
#include "Neighbors.h"
#include "core/Elements.h"
#include <gemmi/symmetry.hpp>
#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace forma {

CrystalInfo diamondCrystal(int z, double a) {
    CrystalInfo c;
    c.cell = Lattice(CellParams{a, a, a, 90, 90, 90});
    c.spaceGroup = QStringLiteral("F d -3 m:1");
    c.spaceGroupNumber = 227;
    c.symmetryValid = true;
    c.symmetryNote = QStringLiteral("Diamond cubic, origin choice 1, Wyckoff 8a");
    const double f[8][3] = {{0, 0, 0}, {0, .5, .5}, {.5, 0, .5}, {.5, .5, 0},
                            {.25, .25, .25}, {.25, .75, .75}, {.75, .25, .75}, {.75, .75, .25}};
    for (auto& p : f) c.basis.push_back({z, {p[0], p[1], p[2]}, elementSymbol(z), 1.0, 0});
    return c;
}

CrystalInfo rockSaltCrystal(int zc, int za, double a) {
    CrystalInfo c;
    c.cell = Lattice(CellParams{a, a, a, 90, 90, 90});
    c.spaceGroup = QStringLiteral("F m -3 m");
    c.spaceGroupNumber = 225;
    c.symmetryValid = true;
    c.symmetryNote = QStringLiteral("Rock salt: cation 4a, anion 4b");
    const double fcc[4][3] = {{0, 0, 0}, {0, .5, .5}, {.5, 0, .5}, {.5, .5, 0}};
    for (auto& p : fcc) c.basis.push_back({zc, {p[0], p[1], p[2]}, elementSymbol(zc), 1.0, +1});
    for (auto& p : fcc) c.basis.push_back({za, {p[0] + .5 - std::floor(p[0] + .5), p[1] + .5 - std::floor(p[1] + .5), p[2] + .5 - std::floor(p[2] + .5)}, elementSymbol(za), 1.0, -1});
    return c;
}

size_t estimateSupercellBytes(const CrystalInfo& c, int na, int nb, int nc) {
    size_t sites = c.basis.size() * size_t(std::max(na, 0)) * size_t(std::max(nb, 0)) * size_t(std::max(nc, 0));
    // atom record + ~2 bonds/atom + GPU instances + picking/index structures
    return sites * (sizeof(Atom) + 2 * sizeof(Bond) + 160);
}

void perceivePeriodicBonds(Structure& s, double tol) {
    s.bonds.clear();
    if (s.atoms.empty()) { s.finalize(); return; }
    double maxCov = 0;
    for (const Atom& a : s.atoms) maxCov = std::max(maxCov, element(a.z).covalent);
    double cutoff = 2 * maxCov + tol;
    std::vector<Vec3> pos(s.atoms.size());
    for (size_t i = 0; i < pos.size(); ++i) pos[i] = s.atoms[i].pos;
    if (auto L = s.periodicLattice()) {
        auto nb = periodicNeighbors(pos, *L, cutoff);
        for (size_t i = 0; i < nb.size(); ++i)
            for (const PeriodicNeighbor& p : nb[i]) {
                const Atom& ai = s.atoms[i];
                const Atom& aj = s.atoms[p.j];
                double lim = element(ai.z).covalent + element(aj.z).covalent + tol;
                if (p.dist > lim || p.dist < 0.4) continue;
                // keep each periodic pair once: (i<j) or (i==j with positive image), or i>j handled by partner
                bool keep = int(i) < p.j || (int(i) == p.j && (p.image[0] > 0 || (p.image[0] == 0 && (p.image[1] > 0 || (p.image[1] == 0 && p.image[2] > 0)))));
                if (!keep) continue;
                Bond b;
                b.id = s.nextBondId++;
                b.a = ai.id;
                b.b = aj.id;
                b.order = BondOrder::Single;
                b.inferred = true;
                for (int t = 0; t < 3; ++t) b.image[t] = p.image[t];
                s.bonds.push_back(b);
            }
    } else {
        NeighborGrid grid(pos, cutoff);
        for (size_t i = 0; i < pos.size(); ++i) {
            grid.query(pos[i], cutoff, [&](int j, double d2) {
                if (j <= int(i)) return;
                double d = std::sqrt(d2);
                double lim = element(s.atoms[i].z).covalent + element(s.atoms[j].z).covalent + tol;
                if (d > lim || d < 0.4) return;
                s.addBond(s.atoms[i].id, s.atoms[j].id, BondOrder::Single, true);
            });
        }
    }
    s.connectivityInferred = true;
    s.finalize();
}

std::shared_ptr<Structure> buildSupercell(const CrystalInfo& c, const QString& name, double tol) {
    auto s = std::make_shared<Structure>();
    s->name = name;
    s->kind = StructureKind::Crystal;
    s->crystal = c;
    s->sourceFormat = QStringLiteral("generated");
    const int na = c.rep[0], nb = c.rep[1], nc = c.rep[2];
    s->atoms.reserve(c.basis.size() * size_t(na) * nb * nc);
    for (int k = 0; k < nc; ++k)
        for (int j = 0; j < nb; ++j)
            for (int i = 0; i < na; ++i)
                for (size_t bi = 0; bi < c.basis.size(); ++bi) {
                    const BasisSite& site = c.basis[bi];
                    Atom a;
                    a.z = site.z;
                    a.charge = site.charge;
                    a.occupancy = site.occupancy;
                    a.label = site.label;
                    a.basisIndex = int(bi);
                    a.image[0] = i; a.image[1] = j; a.image[2] = k;
                    a.pos = c.cell.toCartesian(site.frac + Vec3{double(i), double(j), double(k)});
                    s->addAtom(a);
                }
    s->finalize();
    perceivePeriodicBonds(*s, tol);
    s->connectivityInferred = true;
    return s;
}

std::vector<DisplayImage> boundaryImages(const Structure& s, double tolFrac) {
    std::vector<DisplayImage> out;
    auto L = s.periodicLattice();
    if (!L) return out;
    for (int i = 0; i < int(s.atoms.size()); ++i) {
        Vec3 f = L->toFractional(s.atoms[i].pos);
        bool onLow[3];
        for (int a = 0; a < 3; ++a) onLow[a] = std::abs(f[a]) < tolFrac || std::abs(f[a] - 1.0) < tolFrac;
        // every non-empty combination of shifts along axes where the site lies on a low face
        for (int mask = 1; mask < 8; ++mask) {
            bool ok = true;
            int sh[3] = {0, 0, 0};
            for (int a = 0; a < 3; ++a)
                if (mask & (1 << a)) {
                    if (!onLow[a]) { ok = false; break; }
                    sh[a] = std::abs(f[a]) < tolFrac ? 1 : -1;
                }
            if (!ok) continue;
            DisplayImage d;
            d.atomIndex = i;
            for (int a = 0; a < 3; ++a) d.shift[a] = sh[a];
            d.pos = s.atoms[i].pos + L->toCartesian({double(sh[0]), double(sh[1]), double(sh[2])});
            out.push_back(d);
        }
    }
    return out;
}

static std::shared_ptr<Structure> rebuildFromFractional(const Structure& src, const CrystalInfo& newInfo) {
    auto s = std::make_shared<Structure>(src);
    Lattice oldL = src.crystal->supercell();
    Lattice newL = newInfo.supercell();
    for (Atom& a : s->atoms) a.pos = newL.toCartesian(oldL.toFractional(a.pos));
    s->crystal = newInfo;
    perceivePeriodicBonds(*s, 0.45);
    return s;
}

std::shared_ptr<Structure> withCellParams(const Structure& s, const CellParams& p, QString* error) {
    if (!s.crystal) { if (error) *error = QStringLiteral("Not a crystal"); return nullptr; }
    QString why;
    if (!Lattice::validParams(p, &why)) { if (error) *error = why; return nullptr; }
    CrystalInfo ci = *s.crystal;
    bool shapeChanged = std::abs(p.alpha - ci.cell.params().alpha) > 1e-9 || std::abs(p.beta - ci.cell.params().beta) > 1e-9 ||
                        std::abs(p.gamma - ci.cell.params().gamma) > 1e-9 ||
                        (ci.cell.params().a == ci.cell.params().b) != (p.a == p.b) || (ci.cell.params().b == ci.cell.params().c) != (p.b == p.c);
    ci.cell = Lattice(p);
    if (shapeChanged && ci.symmetryValid) {
        ci.symmetryValid = false;
        ci.symmetryNote = QStringLiteral("Cell metric changed; recorded symmetry no longer guaranteed (verify or treat as P1)");
    }
    auto out = rebuildFromFractional(s, ci);
    if (shapeChanged) {
        SymmetryCheck sc = verifySymmetry(*out);
        if (sc.checked && sc.valid) { out->crystal->symmetryValid = true; out->crystal->symmetryNote = sc.message; }
    }
    return out;
}

std::shared_ptr<Structure> replicate(const Structure& s, int na, int nb, int nc, QString* error) {
    if (!s.crystal) { if (error) *error = QStringLiteral("Not a crystal"); return nullptr; }
    if (na < 1 || nb < 1 || nc < 1 || na > 200 || nb > 200 || nc > 200) {
        if (error) *error = QStringLiteral("Replication must be between 1 and 200 along each axis");
        return nullptr;
    }
    CrystalInfo ci = *s.crystal;
    ci.rep[0] = na; ci.rep[1] = nb; ci.rep[2] = nc;
    auto out = buildSupercell(ci, s.name);
    out->warnings = s.warnings;
    return out;
}

std::shared_ptr<Structure> makeVacancies(const Structure& s, const std::vector<AtomId>& ids, EditScope scope) {
    auto out = std::make_shared<Structure>(s);
    std::vector<AtomId> remove = ids;
    if (scope == EditScope::EquivalentSites && s.crystal) {
        std::set<int> basis;
        for (AtomId id : ids) if (const Atom* a = s.atom(id)) basis.insert(a->basisIndex);
        remove.clear();
        for (const Atom& a : s.atoms) if (basis.count(a.basisIndex)) remove.push_back(a.id);
        // periodic edit: the basis itself loses these sites
        std::vector<BasisSite> nb;
        for (int i = 0; i < int(out->crystal->basis.size()); ++i) if (!basis.count(i)) nb.push_back(out->crystal->basis[i]);
        out->crystal->basis = nb;
        // remap basis indices
        std::map<int, int> remap;
        int k = 0;
        for (int i = 0; i < int(s.crystal->basis.size()); ++i) if (!basis.count(i)) remap[i] = k++;
        for (Atom& a : out->atoms) if (remap.count(a.basisIndex)) a.basisIndex = remap[a.basisIndex];
    }
    out->removeAtoms(remove);
    if (out->crystal) {
        SymmetryCheck sc = verifySymmetry(*out);
        out->crystal->symmetryValid = sc.checked && sc.valid;
        out->crystal->symmetryNote = sc.checked ? sc.message : QStringLiteral("Symmetry not re-verified (structure too large); treat as P1");
        if (!out->crystal->symmetryValid) out->warnings << QStringLiteral("Vacancy breaks the recorded space-group symmetry; structure is now P1.");
    }
    return out;
}

std::shared_ptr<Structure> substituteSites(const Structure& s, const std::vector<AtomId>& ids, int newZ, EditScope scope) {
    auto out = std::make_shared<Structure>(s);
    std::set<int> basis;
    std::unordered_set<AtomId> direct(ids.begin(), ids.end());
    if (scope == EditScope::EquivalentSites && s.crystal) {
        for (AtomId id : ids) if (const Atom* a = s.atom(id)) basis.insert(a->basisIndex);
        for (int bi : basis) if (bi >= 0 && bi < int(out->crystal->basis.size())) {
            out->crystal->basis[bi].z = newZ;
            out->crystal->basis[bi].label = elementSymbol(newZ);
        }
    }
    for (Atom& a : out->atoms) {
        if (direct.count(a.id) || basis.count(a.basisIndex)) {
            a.z = newZ;
            a.label = elementSymbol(newZ);
            a.isotope = 0;
        }
    }
    out->finalize();
    if (out->crystal) {
        perceivePeriodicBonds(*out, 0.45);
        SymmetryCheck sc = verifySymmetry(*out);
        out->crystal->symmetryValid = sc.checked && sc.valid;
        out->crystal->symmetryNote = sc.checked ? sc.message : QStringLiteral("Symmetry not re-verified; treat as P1");
    }
    return out;
}

static std::shared_ptr<Structure> cropImpl(const Structure& s, const std::function<bool(const Vec3&)>& inside, const QString& how) {
    auto out = std::make_shared<Structure>();
    out->name = s.name + QStringLiteral(" particle");
    out->kind = StructureKind::Particle;
    out->sourceFormat = QStringLiteral("generated");
    // Include periodic images so the particle can extend beyond one supercell.
    std::vector<Atom> cand;
    if (auto L = s.periodicLattice()) {
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                for (int c = -1; c <= 1; ++c)
                    for (const Atom& at : s.atoms) {
                        Atom x = at;
                        x.pos = at.pos + L->toCartesian({double(a), double(b), double(c)});
                        if (inside(x.pos)) cand.push_back(x);
                    }
    } else {
        for (const Atom& at : s.atoms) if (inside(at.pos)) cand.push_back(at);
    }
    // Deduplicate coincident positions (from images) deterministically.
    std::vector<Atom> kept;
    std::vector<Vec3> pos;
    for (const Atom& a : cand) pos.push_back(a.pos);
    NeighborGrid grid(pos, 1.0);
    std::vector<bool> dead(cand.size(), false);
    for (size_t i = 0; i < cand.size(); ++i) {
        if (dead[i]) continue;
        grid.query(pos[i], 0.05, [&](int j, double) { if (j > int(i)) dead[j] = true; });
        Atom a = cand[i];
        a.id = kNoAtom;
        a.basisIndex = -1;
        out->addAtom(a);
    }
    out->finalize();
    perceivePeriodicBonds(*out, 0.45);  // non-periodic branch
    out->warnings << QStringLiteral("Finite particle cropped by %1; dangling bonds at the surface are not passivated.").arg(how);
    return out;
}

std::shared_ptr<Structure> cropSphere(const Structure& s, const Vec3& c, double r) {
    return cropImpl(s, [&](const Vec3& p) { return length2(p - c) <= r * r; },
                    QStringLiteral("sphere r = %1 \u00C5").arg(r, 0, 'f', 2));
}

std::shared_ptr<Structure> cropBox(const Structure& s, const Vec3& lo, const Vec3& hi) {
    return cropImpl(s, [&](const Vec3& p) { return p.x >= lo.x && p.y >= lo.y && p.z >= lo.z && p.x <= hi.x && p.y <= hi.y && p.z <= hi.z; },
                    QStringLiteral("box"));
}

SurfaceReport analyzeSurface(const Structure& s) {
    SurfaceReport r;
    std::map<int, int> hist;
    std::vector<int> coord(s.atoms.size());
    for (size_t i = 0; i < s.atoms.size(); ++i) {
        coord[i] = int(s.neighbors(int(i)).size());
        hist[coord[i]]++;
    }
    int bulk = 0;
    for (auto& [c, n] : hist) bulk = std::max(bulk, c);
    r.bulkCoordination = bulk;
    for (size_t i = 0; i < s.atoms.size(); ++i)
        if (coord[i] < bulk) { r.surface.push_back(s.atoms[i].id); r.surfaceAtoms++; }
    for (auto& [c, n] : hist) r.histogram.push_back({c, n});
    return r;
}

SymmetryCheck verifySymmetry(const Structure& s, int maxAtoms) {
    SymmetryCheck r;
    if (!s.crystal || s.crystal->spaceGroup.isEmpty() || !s.crystal->periodic) {
        r.message = QStringLiteral("No space group recorded");
        return r;
    }
    if (int(s.atoms.size()) > maxAtoms) { r.message = QStringLiteral("Too many sites to verify interactively"); return r; }
    const gemmi::SpaceGroup* sg = gemmi::find_spacegroup_by_name(s.crystal->spaceGroup.toStdString());
    if (!sg && s.crystal->spaceGroupNumber > 0) sg = gemmi::find_spacegroup_by_number(s.crystal->spaceGroupNumber);
    if (!sg) { r.message = QStringLiteral("Unknown space group"); return r; }
    const CrystalInfo& c = *s.crystal;
    Lattice SL = c.supercell();
    const double rep[3] = {double(c.rep[0]), double(c.rep[1]), double(c.rep[2])};
    // hash wrapped supercell fractional positions
    auto key = [&](const Vec3& f) {
        long long q[3];
        for (int a = 0; a < 3; ++a) {
            double w = f[a] - std::floor(f[a]);
            q[a] = (long long)std::llround(w * 2000.0) % 2000;
        }
        return (q[0] * 2000 + q[1]) * 2000 + q[2];
    };
    std::unordered_map<long long, std::vector<int>> table;
    std::vector<Vec3> fr(s.atoms.size());
    for (size_t i = 0; i < s.atoms.size(); ++i) {
        fr[i] = SL.toFractional(s.atoms[i].pos);
        table[key(fr[i])].push_back(int(i));
    }
    auto findSite = [&](const Vec3& f, int z) {
        long long k0 = key(f);
        auto it = table.find(k0);
        auto match = [&](int idx) {
            if (s.atoms[idx].z != z) return false;
            Vec3 d = fr[idx] - f;
            for (int a = 0; a < 3; ++a) d[a] -= std::round(d[a]);
            return length(SL.toCartesian(d)) < 0.02;
        };
        if (it != table.end()) for (int idx : it->second) if (match(idx)) return true;
        // tolerate rounding at hash bin edges: brute-force neighbours of the key
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dz = -1; dz <= 1; ++dz) {
                    Vec3 g = f + Vec3{dx / 2000.0, dy / 2000.0, dz / 2000.0};
                    auto jt = table.find(key(g));
                    if (jt != table.end()) for (int idx : jt->second) if (match(idx)) return true;
                }
        return false;
    };
    gemmi::GroupOps ops = sg->operations();
    int nops = 0;
    // 1) every point operation must be an isometry of the (possibly edited) metric: RᵀGR = G
    {
        const Mat3& D = c.cell.direct();
        Mat3 G = D.transposed() * D;
        double scale = std::max({G.m[0][0], G.m[1][1], G.m[2][2]});
        for (const gemmi::Op& op : ops) {
            Mat3 R;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) R.m[i][j] = double(op.rot[i][j]) / gemmi::Op::DEN;
            Mat3 H = R.transposed() * G * R;
            double err = 0;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) err = std::max(err, std::abs(H.m[i][j] - G.m[i][j]));
            if (err > 1e-4 * scale) {
                r.checked = true;
                r.valid = false;
                r.operations = int(ops.order());
                r.message = QStringLiteral("Symmetry broken: the edited cell metric is incompatible with %1 (operation %2); treat as P1")
                                .arg(QString::fromStdString(sg->xhm()), QString::fromStdString(op.triplet()));
                return r;
            }
        }
    }
    // 2) every operation maps the sites onto sites of the same species
    auto testOp = [&](const std::function<Vec3(const Vec3&)>& fn) {
        for (size_t i = 0; i < s.atoms.size(); ++i)
            if (!findSite(fn(fr[i]), s.atoms[i].z)) return false;
        return true;
    };
    for (const gemmi::Op& op : ops) {
        ++nops;
        bool ok = testOp([&](const Vec3& f) {
            std::array<double, 3> conv{f.x * rep[0], f.y * rep[1], f.z * rep[2]};
            std::array<double, 3> t = op.apply_to_xyz(conv);
            return Vec3{t[0] / rep[0], t[1] / rep[1], t[2] / rep[2]};
        });
        if (!ok) {
            r.checked = true;
            r.valid = false;
            r.operations = nops;
            r.message = QStringLiteral("Symmetry broken: operation %1 (%2) no longer maps the structure onto itself; treat as P1")
                            .arg(nops).arg(QString::fromStdString(op.triplet()));
            return r;
        }
    }
    for (int a = 0; a < 3; ++a) {
        if (c.rep[a] <= 1) continue;
        bool ok = testOp([&](const Vec3& f) { Vec3 g = f; g[a] += 1.0 / rep[a]; return g; });
        if (!ok) {
            r.checked = true;
            r.valid = false;
            r.message = QStringLiteral("Translational symmetry of the conventional cell is broken (supercell edit); treat as P1");
            return r;
        }
    }
    r.checked = true;
    r.valid = true;
    r.operations = nops;
    r.message = QStringLiteral("All %1 operations of %2 verified").arg(nops).arg(QString::fromStdString(sg->xhm()));
    return r;
}

std::vector<Vec3> planeCellPolygon(const Vec3& O, const Vec3& A, const Vec3& B, const Vec3& C, const Vec3& n, double d) {
    Vec3 corner[8];
    for (int i = 0; i < 8; ++i) corner[i] = O + A * double(i & 1) + B * double((i >> 1) & 1) + C * double((i >> 2) & 1);
    const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    std::vector<Vec3> pts;
    for (auto& e : edges) {
        double s0 = dot(n, corner[e[0]]) - d, s1 = dot(n, corner[e[1]]) - d;
        if ((s0 < 0 && s1 < 0) || (s0 > 0 && s1 > 0)) continue;
        if (std::abs(s0 - s1) < 1e-12) {
            if (std::abs(s0) < 1e-12) { pts.push_back(corner[e[0]]); pts.push_back(corner[e[1]]); }
            continue;
        }
        double t = s0 / (s0 - s1);
        pts.push_back(lerp(corner[e[0]], corner[e[1]], t));
    }
    // dedupe
    std::vector<Vec3> uniq;
    for (const Vec3& p : pts) {
        bool dup = false;
        for (const Vec3& q : uniq) if (length2(p - q) < 1e-12) { dup = true; break; }
        if (!dup) uniq.push_back(p);
    }
    if (uniq.size() < 3) return {};
    Vec3 c;
    for (const Vec3& p : uniq) c += p;
    c = c / double(uniq.size());
    Vec3 u = anyPerpendicular(n), v = cross(n, u);
    std::sort(uniq.begin(), uniq.end(), [&](const Vec3& p, const Vec3& q) {
        return std::atan2(dot(p - c, v), dot(p - c, u)) < std::atan2(dot(q - c, v), dot(q - c, u));
    });
    return uniq;
}

double polygonArea(const std::vector<Vec3>& poly) {
    if (poly.size() < 3) return 0;
    Vec3 acc;
    for (size_t i = 1; i + 1 < poly.size(); ++i) acc += cross(poly[i] - poly[0], poly[i + 1] - poly[0]);
    return 0.5 * length(acc);
}

QString spaceGroupLabel(const CrystalInfo& c) {
    if (!c.symmetryValid) return QStringLiteral("P1 (symmetry broken by edit)");
    QString hm = c.spaceGroup;
    int colon = hm.indexOf(QLatin1Char(':'));
    if (colon > 0) hm = hm.left(colon);
    hm.remove(QLatin1Char(' '));
    return QStringLiteral("%1 (%2)").arg(hm).arg(c.spaceGroupNumber);
}

} // namespace forma
