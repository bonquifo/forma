#include "SceneTreeModel.h"
#include "AppController.h"
#include "science/Orbital.h"
#include <QLocale>

namespace forma {

SceneTreeModel::SceneTreeModel(AppController* app) : m_app(app) {}

static bool showVirtualRows(const SceneObject& o) {
    auto* sd = o.as<StructureData>();
    if (!sd || !sd->structure) return false;
    return sd->structure->kind == StructureKind::Molecule || sd->structure->kind == StructureKind::Biomolecule;
}

bool SceneTreeModel::isExpanded(ObjectId id) const {
    auto it = m_expanded.find(id);
    if (it != m_expanded.end()) return it->second;
    const SceneObject* o = m_app->document().object(id);
    return o ? o->expanded : true;
}

void SceneTreeModel::rebuild() {
    beginResetModel();
    m_rows.clear();
    const Document& doc = m_app->document();
    const bool filtering = !m_filter.isEmpty();
    std::function<bool(ObjectId)> subtreeMatches = [&](ObjectId id) -> bool {
        const SceneObject* o = doc.object(id);
        if (!o) return false;
        if (o->name.contains(m_filter, Qt::CaseInsensitive)) return true;
        for (ObjectId c : doc.children(id))
            if (subtreeMatches(c)) return true;
        return false;
    };
    std::function<void(ObjectId, int)> walk = [&](ObjectId id, int depth) {
        const SceneObject* o = doc.object(id);
        if (!o) return;
        if (filtering && !subtreeMatches(id)) return;
        auto kids = doc.children(id);
        const bool virt = showVirtualRows(*o);
        Row r{id, Virtual::None, depth, !kids.empty() || virt};
        m_rows.push_back(r);
        if (!filtering && !isExpanded(id)) return;
        if (virt && !filtering) {
            m_rows.push_back({id, Virtual::Atoms, depth + 1, false});
            m_rows.push_back({id, Virtual::Bonds, depth + 1, false});
        }
        for (ObjectId c : kids) walk(c, depth + 1);
    };
    for (ObjectId r : doc.roots()) walk(r, 0);
    // connector lines: last-sibling flags (reverse scan) and ancestor pass-through columns
    std::vector<bool> seen;
    for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
        const int d = m_rows[i].depth;
        if (int(seen.size()) <= d) seen.resize(d + 1, false);
        m_rows[i].last = !seen[d];
        seen[d] = true;
        for (size_t k = d + 1; k < seen.size(); ++k) seen[k] = false;
    }
    std::vector<bool> lastAt;
    for (Row& r : m_rows) {
        if (int(lastAt.size()) <= r.depth) lastAt.resize(r.depth + 1, true);
        r.guides.clear();
        for (int k = 0; k + 1 < r.depth; ++k) r.guides.push_back(!lastAt[k + 1]);
        lastAt[r.depth] = r.last;
    }
    endResetModel();
    emit countChanged();
}

void SceneTreeModel::refreshFlags() {
    if (m_rows.empty()) return;
    emit dataChanged(index(0), index(int(m_rows.size()) - 1), {SelectedRole, VisibleRole, EffectiveVisibleRole, NameRole, DetailRole});
}

void SceneTreeModel::setFilter(const QString& f) {
    if (f == m_filter) return;
    m_filter = f;
    emit filterChanged();
    rebuild();
}

void SceneTreeModel::toggleExpanded(int r) {
    const Row* row = this->row(r);
    if (!row || row->virt != Virtual::None) return;
    m_expanded[row->id] = !isExpanded(row->id);
    rebuild();
}

int SceneTreeModel::rowOf(quint64 id) const {
    for (size_t i = 0; i < m_rows.size(); ++i)
        if (m_rows[i].id == id && m_rows[i].virt == Virtual::None) return int(i);
    return -1;
}

int SceneTreeModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }

QHash<int, QByteArray> SceneTreeModel::roleNames() const {
    return {{NameRole, "name"},          {DepthRole, "depth"},       {IconRole, "icon"},
            {HasChildrenRole, "hasChildren"}, {ExpandedRole, "expanded"}, {VisibleRole, "objectVisible"},
            {SelectedRole, "selected"},  {ObjectIdRole, "objectId"}, {VirtualRole, "virtualKind"},
            {DetailRole, "detail"},      {EffectiveVisibleRole, "effectiveVisible"}, {MatchRole, "match"},
            {CanHideRole, "canHide"},    {LastRole, "lastChild"},    {GuidesRole, "guides"}};
}

static QString iconFor(const SceneObject& o) {
    switch (o.kind) {
    case ObjectKind::Group: {
        auto* g = o.as<GroupData>();
        return g ? g->icon : QStringLiteral("group");
    }
    case ObjectKind::Structure: {
        auto* sd = o.as<StructureData>();
        if (sd && sd->structure) {
            if (sd->structure->crystal) return QStringLiteral("lattice");
            if (sd->structure->kind == StructureKind::Biomolecule) return QStringLiteral("protein");
            if (sd->structure->atoms.size() == 1) return QStringLiteral("atom");
        }
        return QStringLiteral("molecule");
    }
    case ObjectKind::UnitCell: return QStringLiteral("cube");
    case ObjectKind::Plane: return QStringLiteral("plane");
    case ObjectKind::Measurement: {
        auto* m = o.as<MeasurementData>();
        if (m && m->type == MeasureType::Dihedral) return QStringLiteral("torsion");
        if (m && m->type == MeasureType::Angle) return QStringLiteral("angle");
        return QStringLiteral("ruler");
    }
    case ObjectKind::Annotation: return QStringLiteral("note");
    case ObjectKind::Orbital: return QStringLiteral("orbital");
    case ObjectKind::NodalSurfaces: return QStringLiteral("nodes");
    case ObjectKind::Axes: return QStringLiteral("axes");
    case ObjectKind::Volume: return QStringLiteral("volume");
    case ObjectKind::Nucleus: return QStringLiteral("nucleus");
    }
    return QStringLiteral("group");
}

QVariant SceneTreeModel::data(const QModelIndex& index, int role) const {
    const Row* r = row(index.row());
    if (!r) return {};
    const Document& doc = m_app->document();
    const SceneObject* o = doc.object(r->id);
    if (!o) return {};
    const Selection& sel = m_app->selection();
    const QLocale loc = QLocale::system();
    auto* sd = o->as<StructureData>();
    switch (role) {
    case NameRole:
        if (r->virt == Virtual::Atoms) return QStringLiteral("Atoms (%1)").arg(loc.toString(qlonglong(sd && sd->structure ? sd->structure->atoms.size() : 0)));
        if (r->virt == Virtual::Bonds) return QStringLiteral("Bonds (%1)").arg(loc.toString(qlonglong(sd && sd->structure ? sd->structure->bonds.size() : 0)));
        return o->name;
    case DepthRole: return r->depth;
    case IconRole:
        if (r->virt == Virtual::Atoms) return QStringLiteral("atoms");
        if (r->virt == Virtual::Bonds) return QStringLiteral("bonds");
        return iconFor(*o);
    case HasChildrenRole: return r->hasChildren;
    case ExpandedRole: return r->virt == Virtual::None && isExpanded(r->id);
    case VisibleRole:
        if (r->virt == Virtual::Atoms) return sd ? sd->showAtoms : true;
        if (r->virt == Virtual::Bonds) return sd ? sd->showBonds : true;
        return o->visible;
    case EffectiveVisibleRole: return doc.effectivelyVisible(r->id);
    case SelectedRole:
        if (r->virt == Virtual::Atoms) {
            auto it = sel.atoms.find(r->id);
            return sd && sd->structure && it != sel.atoms.end() && it->second.size() == sd->structure->atoms.size() && !it->second.empty();
        }
        if (r->virt == Virtual::Bonds) {
            auto it = sel.bonds.find(r->id);
            return sd && sd->structure && it != sel.bonds.end() && it->second.size() == sd->structure->bonds.size() && !it->second.empty();
        }
        return sel.hasObject(r->id);
    case ObjectIdRole: return QVariant::fromValue<quint64>(r->id);
    case VirtualRole:
        return r->virt == Virtual::Atoms ? QStringLiteral("atoms") : r->virt == Virtual::Bonds ? QStringLiteral("bonds") : QString();
    case DetailRole: {
        if (r->virt != Virtual::None) return QString();
        if (auto* od = o->as<OrbitalData>()) return orbitalLabel({od->n, od->l, od->m});
        return QString();
    }
    case MatchRole: return !m_filter.isEmpty() && o->name.contains(m_filter, Qt::CaseInsensitive);
    case CanHideRole: return true;
    case LastRole: return r->last;
    case GuidesRole: {
        QVariantList g;
        for (bool b : r->guides) g.append(b);
        return g;
    }
    }
    return {};
}

} // namespace forma
