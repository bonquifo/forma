// Selection shared by every viewport and panel.  Objects are selected by stable
// ObjectId; atoms and bonds by (structure ObjectId, stable atom/bond id).
#pragma once
#include "SceneObjects.h"
#include <map>
#include <set>

namespace forma {

struct Selection {
    std::set<ObjectId> objects;
    std::map<ObjectId, std::set<AtomId>> atoms;   // structure -> atoms
    std::map<ObjectId, std::set<BondId>> bonds;   // structure -> bonds
    ObjectId primary = kNoObject;                 // inspector focus (last clicked object)

    bool empty() const { return objects.empty() && atomCount() == 0 && bondCount() == 0; }
    size_t atomCount() const { size_t n = 0; for (auto& [k, v] : atoms) n += v.size(); return n; }
    size_t bondCount() const { size_t n = 0; for (auto& [k, v] : bonds) n += v.size(); return n; }
    bool hasAtom(ObjectId s, AtomId a) const { auto it = atoms.find(s); return it != atoms.end() && it->second.count(a); }
    bool hasBond(ObjectId s, BondId b) const { auto it = bonds.find(s); return it != bonds.end() && it->second.count(b); }
    bool hasObject(ObjectId id) const { return objects.count(id) > 0; }
    void clear() { objects.clear(); atoms.clear(); bonds.clear(); primary = kNoObject; }
    bool operator==(const Selection&) const = default;
};

enum class SelectOp { Replace, Add, Toggle, Remove };

struct Hover {
    ObjectId object = kNoObject;
    AtomId atom = kNoAtom;
    BondId bond = 0;
    bool operator==(const Hover&) const = default;
};

} // namespace forma
