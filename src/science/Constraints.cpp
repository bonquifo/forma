#include "Constraints.h"
#include "Geometry.h"
#include <unordered_set>

namespace forma {

std::vector<ConstraintResidual> evaluateConstraints(const Document& doc, ObjectId sid, const Structure* ov) {
    std::vector<ConstraintResidual> out;
    for (ObjectId id : doc.order) {
        const SceneObject* o = doc.object(id);
        if (!o) continue;
        const MeasurementData* m = o->as<MeasurementData>();
        if (!m || !m->constraint) continue;
        bool touches = std::any_of(m->refs.begin(), m->refs.end(), [&](const AtomRef& r) { return r.structure == sid; });
        if (!touches) continue;
        MeasureResult v = evaluateMeasurementWith(doc, *m, sid, ov);
        ConstraintResidual c;
        c.measurement = id;
        c.name = o->name;
        c.type = m->type;
        c.target = m->target;
        c.defined = v.ok;
        c.value = v.value;
        c.residual = m->type == MeasureType::Dihedral ? wrapDegrees(v.value - m->target) : v.value - m->target;
        c.satisfied = v.ok && std::abs(c.residual) <= m->tolerance + 1e-12;
        out.push_back(c);
    }
    return out;
}

bool allSatisfied(const std::vector<ConstraintResidual>& r) {
    return std::all_of(r.begin(), r.end(), [](const ConstraintResidual& c) { return c.satisfied; });
}

ConstraintSolve solveConstraints(const Document& doc, ObjectId sid, const Structure& start, const std::vector<AtomId>& pinnedIds, int maxIt) {
    ConstraintSolve res;
    auto s = std::make_shared<Structure>(start);
    std::unordered_set<AtomId> pinned(pinnedIds.begin(), pinnedIds.end());
    for (const Atom& a : s->atoms) if (a.frozen) pinned.insert(a.id);
    struct C { const MeasurementData* m; ObjectId id; };
    std::vector<C> cs;
    for (ObjectId id : doc.order) {
        const SceneObject* o = doc.object(id);
        if (!o) continue;
        const MeasurementData* m = o->as<MeasurementData>();
        if (!m || !m->constraint) continue;
        if (std::all_of(m->refs.begin(), m->refs.end(), [&](const AtomRef& r) { return r.structure == sid; })) cs.push_back({m, id});
    }
    auto movable = [&](AtomId id) { return !pinned.count(id); };
    auto applyDistance = [&](AtomId ia, AtomId ib, double target) {
        Atom* a = s->atomMut(ia);
        Atom* b = s->atomMut(ib);
        if (!a || !b) return;
        Vec3 d = b->pos - a->pos;
        double len = length(d);
        if (len < 1e-9) return;
        double err = len - target;
        Vec3 u = d / len;
        bool ma = movable(ia), mb = movable(ib);
        if (ma && mb) { a->pos += u * (err * 0.5); b->pos -= u * (err * 0.5); }
        else if (ma) a->pos += u * err;
        else if (mb) b->pos -= u * err;
    };
    int it = 0;
    for (; it < maxIt; ++it) {
        double worst = 0;
        for (const C& c : cs) {
            const MeasurementData& m = *c.m;
            if (m.refs.size() < 2) continue;
            const Atom* a0 = s->atom(m.refs[0].atom);
            const Atom* a1 = s->atom(m.refs[1].atom);
            if (!a0 || !a1) continue;
            if (m.type == MeasureType::Distance) {
                double e = length(a1->pos - a0->pos) - m.target;
                worst = std::max(worst, std::abs(e) / std::max(m.tolerance, 1e-9));
                applyDistance(a0->id, a1->id, m.target);
            } else if (m.type == MeasureType::Angle && m.refs.size() >= 3) {
                const Atom* a2 = s->atom(m.refs[2].atom);
                if (!a2) continue;
                MeasureResult cur = measureAngle(a0->pos, a1->pos, a2->pos);
                if (!cur.ok) continue;
                worst = std::max(worst, std::abs(cur.value - m.target) / std::max(m.tolerance, 1e-9));
                double la = length(a0->pos - a1->pos), lb = length(a2->pos - a1->pos);
                double d13 = std::sqrt(std::max(0.0, la * la + lb * lb - 2 * la * lb * std::cos(m.target * kDeg)));
                applyDistance(a0->id, a2->id, d13);
            } else if (m.type == MeasureType::Dihedral && m.refs.size() >= 4) {
                const Atom* a2 = s->atom(m.refs[2].atom);
                const Atom* a3 = s->atom(m.refs[3].atom);
                if (!a2 || !a3) continue;
                MeasureResult cur = measureDihedral(a0->pos, a1->pos, a2->pos, a3->pos);
                if (!cur.ok) continue;
                double e = wrapDegrees(cur.value - m.target);
                worst = std::max(worst, std::abs(e) / std::max(m.tolerance, 1e-9));
                Vec3 axis = normalize(a2->pos - a1->pos);
                if (movable(a3->id)) {
                    Atom* t = s->atomMut(a3->id);
                    Quat q = Quat::fromAxisAngle(axis, -e * kDeg);
                    t->pos = a2->pos + q.rotate(t->pos - a2->pos);
                } else if (movable(a0->id)) {
                    Atom* t = s->atomMut(a0->id);
                    Quat q = Quat::fromAxisAngle(axis, e * kDeg);
                    t->pos = a1->pos + q.rotate(t->pos - a1->pos);
                }
            }
        }
        if (worst <= 1.0) break;
    }
    s->finalize();
    res.iterations = it;
    res.residuals = evaluateConstraints(doc, sid, s.get());
    res.ok = allSatisfied(res.residuals);
    if (res.ok) {
        res.result = s;
        res.message = cs.empty() ? QStringLiteral("No active constraints") : QStringLiteral("All %1 constraints satisfied after %2 iterations").arg(cs.size()).arg(it);
    } else {
        double worst = 0;
        for (const auto& r : res.residuals) worst = std::max(worst, std::abs(r.residual));
        res.message = QStringLiteral("Constraints conflict: largest residual %1 after %2 iterations. The last valid model is kept.")
                          .arg(worst, 0, 'f', 4).arg(it);
    }
    return res;
}

} // namespace forma
