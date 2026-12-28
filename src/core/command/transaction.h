#pragma once

#include "core/project.h"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace kuml {

// One undoable change: the state of every touched element and diagram before
// and after it. Created by Transaction::commit().
class Edit {
public:
    const std::string& labelKey() const { return labelKey_; } // i18n key, e.g. "edit.rename"

private:
    friend class Transaction;
    friend class CommandStack;

    template <class T>
    struct Change {
        std::optional<T> before; // empty: did not exist
        std::optional<T> after;  // empty: was deleted
    };

    void apply(Project& project) const;
    void revert(Project& project) const;
    void absorb(Edit&& next);
    bool empty() const { return elements_.empty() && diagrams_.empty(); }

    std::string labelKey_;
    std::string mergeKey_;
    std::map<ElementId, Change<Element>> elements_;
    std::map<DiagramId, Change<Diagram>> diagrams_;
};

// Undo and redo history of one project.
class CommandStack {
public:
    bool canUndo() const { return position_ > 0; }
    bool canRedo() const { return position_ < edits_.size(); }
    const Edit* undoEdit() const { return canUndo() ? &edits_[position_ - 1] : nullptr; }
    const Edit* redoEdit() const { return canRedo() ? &edits_[position_] : nullptr; }
    void undo(Project& project);
    void redo(Project& project);
    void clear();

    // Ends a drag: the next edit starts a new undo step even with the same merge key.
    void breakMerge() { mergeAllowed_ = false; }

    bool isModified() const { return savedPosition_ != position_; }
    void markSaved();
    // The current state is not in any file, for example after an import.
    void markUnsaved() { savedPosition_.reset(); }

    // Grows with every change, undo and redo. Compare it to detect changes.
    std::size_t revision() const { return revision_; }

private:
    friend class Transaction;
    void push(Edit edit);

    std::vector<Edit> edits_;
    std::size_t position_ = 0;
    std::optional<std::size_t> savedPosition_ = 0;
    std::size_t revision_ = 0;
    bool mergeAllowed_ = false;
};

// The only way to change a project. Changes apply immediately, so later calls
// see earlier ones. Without commit() the destructor rolls everything back.
// Only one transaction may be open on a project at a time.
//
//     Transaction tx(project);
//     tx.edit(classId).name = "Order";
//     tx.commit(stack, "edit.rename");
class Transaction {
public:
    explicit Transaction(Project& project) : project_(project) {}
    ~Transaction();
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    const Project& project() const { return project_; }
    // Every element created, changed or erased so far.
    std::set<ElementId> touchedElements() const;
    std::set<DiagramId> touchedDiagrams() const;

    // Adds an element as the last child of owner, or before position `index`.
    // The reference stays valid until the element is erased.
    Element& create(ElementKind kind, ElementId owner, std::string name = {},
                    std::optional<std::size_t> index = std::nullopt);
    // For changing data. Do not modify id, kind, owner or children through it.
    Element& edit(ElementId id);
    // Changes the owner or the order of siblings. Throws std::invalid_argument
    // if newOwner is inside the moved element.
    void move(ElementId id, ElementId newOwner, std::optional<std::size_t> index = std::nullopt);
    // Removes the element and its children, and nothing else: references and
    // views that point to them are the caller's responsibility.
    void eraseSubtree(ElementId id);

    Diagram& createDiagram(DiagramKind kind, ElementId context, std::string name);
    Diagram& edit(DiagramId id);
    void erase(DiagramId id);
    NodeView& addNode(DiagramId diagram, ElementId element, Rect bounds, ViewId parent = {});
    EdgeView& addEdge(DiagramId diagram, ElementId element, ViewId source, ViewId target);

    // Records the changes as one undo step and returns true, or returns false
    // if nothing changed. Consecutive commits with the same non-empty mergeKey
    // become a single undo step; use one key per drag.
    bool commit(CommandStack& stack, std::string labelKey, std::string mergeKey = {});

private:
    void touch(ElementId id);
    void touch(DiagramId id);
    Element& mutableElement(ElementId id);

    Project& project_;
    Edit edit_;
};

} // namespace kuml
