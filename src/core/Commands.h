// Undoable commands.  Every committed user edit is exactly one Command; drags
// and previews never touch the history until Apply/Enter.
#pragma once
#include "Document.h"
#include <QString>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace forma {

class Command {
public:
    virtual ~Command() = default;
    virtual QString text() const = 0;
    virtual void apply(Document& doc) = 0;
    virtual void revert(Document& doc) = 0;
};

/// Generic snapshot patch: object replacements/additions/removals plus optional
/// replacement of order, saved views, revisions and render settings.
class PatchCommand : public Command {
public:
    explicit PatchCommand(QString text) : m_text(std::move(text)) {}
    QString text() const override { return m_text; }
    void apply(Document& doc) override;
    void revert(Document& doc) override;

    struct Change { ObjectId id; SceneObjectPtr before, after; };
    std::vector<Change> changes;
    std::optional<std::pair<std::vector<ObjectId>, std::vector<ObjectId>>> order;
    std::optional<std::pair<std::vector<SavedView>, std::vector<SavedView>>> views;
    std::optional<std::pair<std::vector<ModelRevision>, std::vector<ModelRevision>>> revisions;
    std::optional<std::pair<RenderSettings, RenderSettings>> render;
    std::optional<std::pair<QString, QString>> title;
    bool empty() const { return changes.empty() && !order && !views && !revisions && !render && !title; }

private:
    QString m_text;
};

/// Helper that records object edits against the live document and produces one PatchCommand.
class DocumentEdit {
public:
    DocumentEdit(const Document& doc, QString text);
    /// Replace an existing object with a modified copy.
    void replace(SceneObjectPtr after);
    /// Add a new object (id must be allocated from the document); inserted after `afterId` or appended.
    void add(SceneObjectPtr obj, ObjectId insertAfter = kNoObject);
    /// Remove an object and all of its descendants.
    void remove(ObjectId id);
    void setViews(std::vector<SavedView> v);
    void setRevisions(std::vector<ModelRevision> r);
    void setRender(const RenderSettings& r);
    void setTitle(const QString& t);
    /// Current (possibly already edited) version of an object within this edit.
    SceneObjectPtr current(ObjectId id) const;
    std::unique_ptr<PatchCommand> finish();

private:
    const Document& m_doc;
    std::unique_ptr<PatchCommand> m_cmd;
    std::vector<ObjectId> m_order;
    bool m_orderChanged = false;
    std::unordered_map<ObjectId, SceneObjectPtr> m_pending;
    std::unordered_map<ObjectId, bool> m_removed;
};

class UndoStack {
public:
    using Listener = std::function<void()>;
    void push(std::unique_ptr<Command> cmd, Document& doc);   // applies the command
    bool canUndo() const { return m_index > 0; }
    bool canRedo() const { return m_index < int(m_stack.size()); }
    QString undoText() const { return canUndo() ? m_stack[m_index - 1]->text() : QString(); }
    QString redoText() const { return canRedo() ? m_stack[m_index]->text() : QString(); }
    void undo(Document& doc);
    void redo(Document& doc);
    void clear();
    void setClean() { m_clean = m_index; }
    bool isClean() const { return m_clean == m_index; }
    int count() const { return int(m_stack.size()); }
    int index() const { return m_index; }
    void setListener(Listener l) { m_listener = std::move(l); }
    void setLimit(int n) { m_limit = n; }

private:
    std::vector<std::unique_ptr<Command>> m_stack;
    int m_index = 0;
    int m_clean = 0;
    int m_limit = 500;
    Listener m_listener;
};

} // namespace forma
