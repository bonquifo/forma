// Depth-aware CPU picking against a render snapshot.
#pragma once
#include "SceneSnapshot.h"
#include <QRectF>
#include <memory>

namespace forma {

struct Ray { Vec3 origin, dir; };   // world space, dir normalised

struct PickHit {
    enum Kind { None, Atom, Bond, Plane, Orbital, Mesh } kind = None;
    ObjectId object = kNoObject;    // structure / plane / orbital object
    AtomId atom = kNoAtom;
    BondId bond = 0;
    double t = 0;
    Vec3 world;
    bool valid() const { return kind != None; }
};

class Picker {
public:
    explicit Picker(SnapshotPtr snap);
    PickHit pick(const Ray& ray) const;
    /// Atoms whose centres project inside `rect` (pixels). `project` maps world → pixel (returns false if behind camera).
    std::vector<std::pair<ObjectId, AtomId>> boxSelect(const QRectF& rect, const std::function<bool(const Vec3&, QPointF&)>& project) const;
    const SceneSnapshot& snapshot() const { return *m_snap; }

private:
    SnapshotPtr m_snap;
    // uniform grid over sphere instances (relative coordinates)
    Vec3 m_lo, m_cell;
    int m_n[3] = {1, 1, 1};
    std::vector<uint32_t> m_cellStart, m_items;
    bool clipped(const Vec3& worldP) const;
    void build();
};

} // namespace forma
