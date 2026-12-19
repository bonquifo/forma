// Flattened scene hierarchy for the Scene dock (expand state, visibility,
// selection, search filter, virtual Atoms/Bonds rows for molecules).
#pragma once
#include "core/SceneObjects.h"
#include <QAbstractListModel>
#include <unordered_map>
#include <vector>

namespace forma {

class AppController;

class SceneTreeModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString filter READ filter NOTIFY filterChanged)
public:
    enum Role {
        NameRole = Qt::UserRole + 1, DepthRole, IconRole, HasChildrenRole, ExpandedRole, VisibleRole, SelectedRole,
        ObjectIdRole, VirtualRole, DetailRole, EffectiveVisibleRole, MatchRole, CanHideRole, LastRole, GuidesRole
    };
    enum class Virtual { None, Atoms, Bonds };
    struct Row {
        ObjectId id = kNoObject;
        Virtual virt = Virtual::None;
        int depth = 0;
        bool hasChildren = false;
        bool last = true;              // last sibling (└ connector)
        std::vector<bool> guides;      // pass-through vertical lines for ancestor columns
    };

    explicit SceneTreeModel(AppController* app);
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void rebuild();                 // structure changed (document / history)
    void refreshFlags();            // selection / visibility changed
    const Row* row(int r) const { return r >= 0 && r < int(m_rows.size()) ? &m_rows[r] : nullptr; }
    int count() const { return int(m_rows.size()); }
    QString filter() const { return m_filter; }
    void setFilter(const QString& f);
    void toggleExpanded(int r);
    bool isExpanded(ObjectId id) const;
    void resetExpansion() { m_expanded.clear(); }
    Q_INVOKABLE int rowOf(quint64 id) const;

signals:
    void countChanged();
    void filterChanged();

private:
    AppController* m_app;
    std::vector<Row> m_rows;
    std::unordered_map<ObjectId, bool> m_expanded;
    std::unordered_map<ObjectId, bool> m_virtExpanded;
    QString m_filter;
    bool rowMatches(const Row& r) const;
};

} // namespace forma
