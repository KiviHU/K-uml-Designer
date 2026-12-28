#include "core/command/transaction.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace kuml {

namespace {

template <class Map, class Changes, class Select>
void restore(Map& map, const Changes& changes, Select select) {
    for (const auto& [id, change] : changes) {
        const auto& state = select(change);
        if (state)
            map.insert_or_assign(id, *state);
        else
            map.erase(id);
    }
}

template <class Changes, class Map>
void finish(Changes& changes, const Map& map) {
    for (auto it = changes.begin(); it != changes.end();) {
        const auto found = map.find(it->first);
        if (found != map.end())
            it->second.after = found->second;
        it = it->second.before == it->second.after ? changes.erase(it) : std::next(it);
    }
}

template <class Changes>
void absorbInto(Changes& into, Changes&& next) {
    for (auto& [id, change] : next) {
        const auto [it, inserted] = into.try_emplace(id, change);
        if (!inserted)
            it->second.after = std::move(change.after);
        if (it->second.before == it->second.after)
            into.erase(it);
    }
}

std::ptrdiff_t clampIndex(std::optional<std::size_t> index, std::size_t size) {
    return static_cast<std::ptrdiff_t>(std::min(index.value_or(size), size));
}

} // namespace

// --- Edit --------------------------------------------------------------------

void Edit::apply(Project& project) const {
    const auto after = [](const auto& change) -> const auto& { return change.after; };
    restore(project.elements_, elements_, after);
    restore(project.diagrams_, diagrams_, after);
}

void Edit::revert(Project& project) const {
    const auto before = [](const auto& change) -> const auto& { return change.before; };
    restore(project.elements_, elements_, before);
    restore(project.diagrams_, diagrams_, before);
}

void Edit::absorb(Edit&& next) {
    absorbInto(elements_, std::move(next.elements_));
    absorbInto(diagrams_, std::move(next.diagrams_));
}

// --- CommandStack ------------------------------------------------------------

void CommandStack::undo(Project& project) {
    if (!canUndo())
        return;
    edits_[--position_].revert(project);
    mergeAllowed_ = false;
    ++revision_;
}

void CommandStack::redo(Project& project) {
    if (!canRedo())
        return;
    edits_[position_++].apply(project);
    mergeAllowed_ = false;
    ++revision_;
}

void CommandStack::clear() {
    edits_.clear();
    position_ = 0;
    savedPosition_ = 0;
    mergeAllowed_ = false;
    ++revision_;
}

void CommandStack::markSaved() {
    savedPosition_ = position_;
    mergeAllowed_ = false;
}

void CommandStack::push(Edit edit) {
    ++revision_;
    if (savedPosition_ && *savedPosition_ > position_)
        savedPosition_.reset(); // the saved state is in the redo part we drop
    edits_.erase(edits_.begin() + static_cast<std::ptrdiff_t>(position_), edits_.end());

    const bool merge = mergeAllowed_ && position_ > 0 && !edit.mergeKey_.empty() &&
                       edits_.back().mergeKey_ == edit.mergeKey_;
    mergeAllowed_ = !edit.mergeKey_.empty();
    if (merge) {
        edits_.back().absorb(std::move(edit));
        if (edits_.back().empty()) { // dragged back to where it started
            edits_.pop_back();
            --position_;
            mergeAllowed_ = false;
        }
        return;
    }
    edits_.push_back(std::move(edit));
    ++position_;
}

// --- Transaction -------------------------------------------------------------

Transaction::~Transaction() {
    if (!edit_.empty())
        edit_.revert(project_);
}

void Transaction::touch(ElementId id) {
    if (edit_.elements_.contains(id))
        return;
    const Element* element = project_.find(id);
    edit_.elements_[id].before = element ? std::optional(*element) : std::nullopt;
}

void Transaction::touch(DiagramId id) {
    if (edit_.diagrams_.contains(id))
        return;
    const Diagram* diagram = project_.find(id);
    edit_.diagrams_[id].before = diagram ? std::optional(*diagram) : std::nullopt;
}

Element& Transaction::mutableElement(ElementId id) {
    Element& element = project_.elements_.at(id);
    touch(id);
    return element;
}

Element& Transaction::create(ElementKind kind, ElementId owner, std::string name,
                             std::optional<std::size_t> index) {
    Element& parent = mutableElement(owner);
    const ElementId id{project_.nextId_++};
    touch(id);
    Element element;
    element.id = id;
    element.kind = kind;
    element.owner = owner;
    element.name = std::move(name);
    element.data = defaultData(kind);
    parent.children.insert(parent.children.begin() + clampIndex(index, parent.children.size()), id);
    return project_.elements_.emplace(id, std::move(element)).first->second;
}

Element& Transaction::edit(ElementId id) { return mutableElement(id); }

void Transaction::move(ElementId id, ElementId newOwner, std::optional<std::size_t> index) {
    Element& element = mutableElement(id);
    if (!element.owner)
        throw std::invalid_argument("the root package cannot be moved");
    for (ElementId up = newOwner; up; up = project_.get(up).owner)
        if (up == id)
            throw std::invalid_argument("an element cannot be moved into itself");

    Element& target = mutableElement(newOwner);
    std::erase(mutableElement(element.owner).children, id);
    element.owner = newOwner;
    target.children.insert(target.children.begin() + clampIndex(index, target.children.size()), id);
}

void Transaction::eraseSubtree(ElementId id) {
    const Element& top = project_.get(id);
    if (!top.owner)
        throw std::invalid_argument("the root package cannot be erased");
    std::erase(mutableElement(top.owner).children, id);
    std::vector<ElementId> open{id};
    while (!open.empty()) {
        const ElementId current = open.back();
        open.pop_back();
        const Element& element = mutableElement(current);
        open.insert(open.end(), element.children.begin(), element.children.end());
        project_.elements_.erase(current);
    }
}

Diagram& Transaction::createDiagram(DiagramKind kind, ElementId context, std::string name) {
    Diagram diagram;
    diagram.id = DiagramId{project_.nextId_++};
    diagram.kind = kind;
    diagram.context = context;
    diagram.name = std::move(name);
    touch(diagram.id);
    return project_.diagrams_.emplace(diagram.id, std::move(diagram)).first->second;
}

Diagram& Transaction::edit(DiagramId id) {
    Diagram& diagram = project_.diagrams_.at(id);
    touch(id);
    return diagram;
}

void Transaction::erase(DiagramId id) {
    touch(id);
    project_.diagrams_.erase(id);
}

NodeView& Transaction::addNode(DiagramId diagram, ElementId element, Rect bounds, ViewId parent) {
    NodeView node;
    node.id = ViewId{project_.nextId_++};
    node.element = element;
    node.parent = parent;
    node.bounds = bounds;
    return edit(diagram).nodes.emplace(node.id, node).first->second;
}

EdgeView& Transaction::addEdge(DiagramId diagram, ElementId element, ViewId source, ViewId target) {
    EdgeView edge;
    edge.id = ViewId{project_.nextId_++};
    edge.element = element;
    edge.source = source;
    edge.target = target;
    return edit(diagram).edges.emplace(edge.id, std::move(edge)).first->second;
}

bool Transaction::commit(CommandStack& stack, std::string labelKey, std::string mergeKey) {
    finish(edit_.elements_, project_.elements_);
    finish(edit_.diagrams_, project_.diagrams_);
    Edit done = std::exchange(edit_, Edit{});
    if (done.empty())
        return false;
    done.labelKey_ = std::move(labelKey);
    done.mergeKey_ = std::move(mergeKey);
    stack.push(std::move(done));
    return true;
}

std::set<ElementId> Transaction::touchedElements() const {
    std::set<ElementId> ids;
    for (const auto& [id, change] : edit_.elements_)
        ids.insert(id);
    return ids;
}

std::set<DiagramId> Transaction::touchedDiagrams() const {
    std::set<DiagramId> ids;
    for (const auto& [id, change] : edit_.diagrams_)
        ids.insert(id);
    return ids;
}

} // namespace kuml
