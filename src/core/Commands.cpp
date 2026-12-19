#include "Commands.h"
#include <algorithm>

namespace forma {

void PatchCommand::apply(Document& doc) {
    if (order) doc.order = order->second;
    for (const Change& c : changes) {
        if (c.after) {
            doc.objects[c.id] = c.after;
            doc.nextObjectId = std::max(doc.nextObjectId, c.id + 1);
        } else {
            doc.objects.erase(c.id);
        }
    }
    if (!order) {
        // keep order consistent for additions/removals when no explicit order was recorded
        for (const Change& c : changes) {
            bool inOrder = std::find(doc.order.begin(), doc.order.end(), c.id) != doc.order.end();
            if (c.after && !inOrder) doc.order.push_back(c.id);
            if (!c.after && inOrder) doc.order.erase(std::remove(doc.order.begin(), doc.order.end(), c.id), doc.order.end());
        }
    }
    if (views) doc.savedViews = views->second;
    if (revisions) doc.revisions = revisions->second;
    if (render) doc.render = render->second;
    if (title) doc.title = title->second;
    doc.revision++;
}

void PatchCommand::revert(Document& doc) {
    for (auto it = changes.rbegin(); it != changes.rend(); ++it) {
        if (it->before) doc.objects[it->id] = it->before;
        else doc.objects.erase(it->id);
    }
    if (order) doc.order = order->first;
    else {
        for (const Change& c : changes) {
            bool inOrder = std::find(doc.order.begin(), doc.order.end(), c.id) != doc.order.end();
            if (c.before && !inOrder) doc.order.push_back(c.id);
            if (!c.before && inOrder) doc.order.erase(std::remove(doc.order.begin(), doc.order.end(), c.id), doc.order.end());
        }
    }
    if (views) doc.savedViews = views->first;
    if (revisions) doc.revisions = revisions->first;
    if (render) doc.render = render->first;
    if (title) doc.title = title->first;
    doc.revision++;
}

DocumentEdit::DocumentEdit(const Document& doc, QString text)
    : m_doc(doc), m_cmd(std::make_unique<PatchCommand>(std::move(text))), m_order(doc.order) {}

SceneObjectPtr DocumentEdit::current(ObjectId id) const {
    if (m_removed.count(id)) return nullptr;
    auto it = m_pending.find(id);
    if (it != m_pending.end()) return it->second;
    return m_doc.objectPtr(id);
}

void DocumentEdit::replace(SceneObjectPtr after) {
    if (!after) return;
    m_pending[after->id] = std::move(after);
}

void DocumentEdit::add(SceneObjectPtr obj, ObjectId insertAfter) {
    if (!obj) return;
    ObjectId id = obj->id;
    m_pending[id] = obj;
    m_removed.erase(id);
    auto pos = m_order.end();
    if (insertAfter != kNoObject) {
        auto it = std::find(m_order.begin(), m_order.end(), insertAfter);
        if (it != m_order.end()) {
            // insert after the anchor's last descendant so the subtree stays contiguous
            pos = it + 1;
            std::vector<ObjectId> desc = m_doc.descendants(insertAfter);
            while (pos != m_order.end() && std::find(desc.begin(), desc.end(), *pos) != desc.end()) ++pos;
        }
    }
    m_order.insert(pos, id);
    m_orderChanged = true;
}

void DocumentEdit::remove(ObjectId id) {
    std::vector<ObjectId> all = m_doc.descendants(id);
    // include objects added within this edit whose parent is being removed
    for (auto& [pid, p] : m_pending)
        if (p && p->parent == id) all.push_back(pid);
    all.push_back(id);
    for (ObjectId r : all) {
        m_removed[r] = true;
        m_pending.erase(r);
        m_order.erase(std::remove(m_order.begin(), m_order.end(), r), m_order.end());
    }
    m_orderChanged = true;
}

void DocumentEdit::setViews(std::vector<SavedView> v) { m_cmd->views = std::make_pair(m_doc.savedViews, std::move(v)); }
void DocumentEdit::setRevisions(std::vector<ModelRevision> r) { m_cmd->revisions = std::make_pair(m_doc.revisions, std::move(r)); }
void DocumentEdit::setRender(const RenderSettings& r) { m_cmd->render = std::make_pair(m_doc.render, r); }
void DocumentEdit::setTitle(const QString& t) { m_cmd->title = std::make_pair(m_doc.title, t); }

std::unique_ptr<PatchCommand> DocumentEdit::finish() {
    for (auto& [id, after] : m_pending) m_cmd->changes.push_back({id, m_doc.objectPtr(id), after});
    for (auto& [id, _] : m_removed)
        if (SceneObjectPtr before = m_doc.objectPtr(id)) m_cmd->changes.push_back({id, before, nullptr});
    if (m_orderChanged) m_cmd->order = std::make_pair(m_doc.order, m_order);
    return std::move(m_cmd);
}

void UndoStack::push(std::unique_ptr<Command> cmd, Document& doc) {
    if (!cmd) return;
    cmd->apply(doc);
    m_stack.erase(m_stack.begin() + m_index, m_stack.end());
    if (m_clean > m_index) m_clean = -1;  // clean state no longer reachable
    m_stack.push_back(std::move(cmd));
    m_index = int(m_stack.size());
    if (int(m_stack.size()) > m_limit) {
        m_stack.erase(m_stack.begin());
        --m_index;
        m_clean = m_clean > 0 ? m_clean - 1 : -1;
    }
    if (m_listener) m_listener();
}

void UndoStack::undo(Document& doc) {
    if (!canUndo()) return;
    m_stack[--m_index]->revert(doc);
    if (m_listener) m_listener();
}

void UndoStack::redo(Document& doc) {
    if (!canRedo()) return;
    m_stack[m_index++]->apply(doc);
    if (m_listener) m_listener();
}

void UndoStack::clear() {
    m_stack.clear();
    m_index = 0;
    m_clean = 0;
    if (m_listener) m_listener();
}

} // namespace forma
