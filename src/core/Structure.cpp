#include "Structure.h"
#include "Elements.h"
#include <algorithm>
#include <map>
#include <unordered_set>

namespace forma {

double bondOrderValue(BondOrder o) {
    switch (o) {
    case BondOrder::Single: return 1.0;
    case BondOrder::Double: return 2.0;
    case BondOrder::Triple: return 3.0;
    case BondOrder::Aromatic: return 1.5;
    default: return 1.0;
    }
}

QString bondOrderName(BondOrder o) {
    switch (o) {
    case BondOrder::Single: return QStringLiteral("Single");
    case BondOrder::Double: return QStringLiteral("Double");
    case BondOrder::Triple: return QStringLiteral("Triple");
    case BondOrder::Aromatic: return QStringLiteral("Aromatic");
    default: return QStringLiteral("Unknown");
    }
}

AtomId Structure::addAtom(Atom a) {
    if (a.id == kNoAtom) a.id = nextAtomId++;
    else nextAtomId = std::max(nextAtomId, a.id + 1);
    atoms.push_back(a);
    return a.id;
}

BondId Structure::addBond(AtomId a, AtomId b, BondOrder order, bool inferred) {
    Bond bd;
    bd.id = nextBondId++;
    bd.a = a;
    bd.b = b;
    bd.order = order;
    bd.inferred = inferred;
    bonds.push_back(bd);
    return bd.id;
}

void Structure::removeAtoms(const std::vector<AtomId>& ids) {
    std::unordered_set<AtomId> rm(ids.begin(), ids.end());
    atoms.erase(std::remove_if(atoms.begin(), atoms.end(), [&](const Atom& a) { return rm.count(a.id) > 0; }), atoms.end());
    bonds.erase(std::remove_if(bonds.begin(), bonds.end(), [&](const Bond& b) { return rm.count(b.a) || rm.count(b.b); }),
                bonds.end());
    finalize();
}

void Structure::removeBond(BondId id) {
    bonds.erase(std::remove_if(bonds.begin(), bonds.end(), [&](const Bond& b) { return b.id == id; }), bonds.end());
    finalize();
}

void Structure::finalize() {
    m_index.clear();
    m_index.reserve(atoms.size() * 2);
    for (int i = 0; i < int(atoms.size()); ++i) {
        m_index[atoms[i].id] = i;
        nextAtomId = std::max(nextAtomId, atoms[i].id + 1);
    }
    m_bondIndex.clear();
    m_adj.assign(atoms.size(), {});
    m_adjBonds.assign(atoms.size(), {});
    for (int i = 0; i < int(bonds.size()); ++i) {
        const Bond& b = bonds[i];
        m_bondIndex[b.id] = i;
        nextBondId = std::max(nextBondId, b.id + 1);
        auto ia = m_index.find(b.a), ib = m_index.find(b.b);
        if (ia == m_index.end() || ib == m_index.end()) continue;
        m_adj[ia->second].push_back(ib->second);
        m_adj[ib->second].push_back(ia->second);
        m_adjBonds[ia->second].push_back(i);
        m_adjBonds[ib->second].push_back(i);
    }
}

int Structure::indexOf(AtomId id) const {
    auto it = m_index.find(id);
    return it == m_index.end() ? -1 : it->second;
}
int Structure::bondIndexOf(BondId id) const {
    auto it = m_bondIndex.find(id);
    return it == m_bondIndex.end() ? -1 : it->second;
}
const Atom* Structure::atom(AtomId id) const {
    int i = indexOf(id);
    return i < 0 ? nullptr : &atoms[i];
}
Atom* Structure::atomMut(AtomId id) {
    int i = indexOf(id);
    return i < 0 ? nullptr : &atoms[i];
}
const Bond* Structure::findBond(AtomId a, AtomId b) const {
    int ia = indexOf(a);
    if (ia < 0) return nullptr;
    for (int bi : m_adjBonds[ia]) {
        const Bond& bd = bonds[bi];
        if ((bd.a == a && bd.b == b) || (bd.a == b && bd.b == a)) return &bd;
    }
    return nullptr;
}

Box3 Structure::bounds(double pad) const {
    Box3 b;
    for (const Atom& a : atoms) b.add(a.pos, pad);
    if (crystal) {
        Lattice L = crystal->supercell();
        for (int i = 0; i < 8; ++i) b.add(L.toCartesian({double(i & 1), double((i >> 1) & 1), double((i >> 2) & 1)}));
    }
    return b;
}

Vec3 Structure::centroid() const {
    Vec3 c;
    if (atoms.empty()) return c;
    for (const Atom& a : atoms) c += a.pos;
    return c / double(atoms.size());
}

std::optional<Lattice> Structure::periodicLattice() const {
    if (!isPeriodic()) return std::nullopt;
    return crystal->supercell();
}

Vec3 Structure::bondEndB(const Bond& b) const {
    const Atom* ab = atom(b.b);
    if (!ab) return {};
    if (!b.periodic() || !crystal) return ab->pos;
    Lattice L = crystal->supercell();
    return ab->pos + L.toCartesian({double(b.image[0]), double(b.image[1]), double(b.image[2])});
}

int Structure::countElement(int z) const {
    return int(std::count_if(atoms.begin(), atoms.end(), [z](const Atom& a) { return a.z == z; }));
}

namespace {
std::vector<std::pair<QString, int>> hillCounts(const std::vector<Atom>& atoms) {
    std::map<QString, int> counts;
    for (const Atom& a : atoms) counts[elementSymbol(a.z)]++;
    std::vector<std::pair<QString, int>> out;
    bool hasC = counts.count(QStringLiteral("C")) > 0;
    if (hasC) {
        out.push_back({QStringLiteral("C"), counts[QStringLiteral("C")]});
        counts.erase(QStringLiteral("C"));
        if (counts.count(QStringLiteral("H"))) {
            out.push_back({QStringLiteral("H"), counts[QStringLiteral("H")]});
            counts.erase(QStringLiteral("H"));
        }
    }
    for (auto& [s, n] : counts) out.push_back({s, n});
    return out;
}
} // namespace

QString Structure::formula() const {
    QString f;
    for (auto& [s, n] : hillCounts(atoms)) f += n == 1 ? s : s + QString::number(n);
    return f;
}

QString Structure::formulaHtml() const {
    QString f;
    for (auto& [s, n] : hillCounts(atoms)) f += n == 1 ? s : s + QStringLiteral("<sub>%1</sub>").arg(n);
    return f;
}

double Structure::molecularMass() const {
    double m = 0;
    for (const Atom& a : atoms) m += element(a.z).mass;
    return m;
}

} // namespace forma
