#include "ui/dialogs/draft.h"

#include "core/command/model_edits.h"
#include "core/model/fields.h"

#include <array>
#include <concepts>
#include <type_traits>
#include <variant>

namespace kuml {

namespace {

// Calls visit(id) for every reference, which it may change.
template <class V>
void editReferences(ElementData& data, V&& visit) {
    std::visit(
        [&](auto& alternative) {
            visitFields(alternative, [&](const char*, auto& field) {
                using F = std::remove_cvref_t<decltype(field)>;
                if constexpr (std::same_as<F, ElementId>) {
                    visit(field);
                } else if constexpr (std::same_as<F, std::vector<ElementId>> || std::same_as<F, std::array<ElementId, 2>>) {
                    for (ElementId& id : field)
                        visit(id);
                } else if constexpr (std::same_as<F, std::vector<Trigger>>) {
                    for (Trigger& trigger : field)
                        visit(trigger.event);
                }
            });
        },
        data);
}

} // namespace

ProjectDraft::Difference ProjectDraft::difference() const {
    Difference d;
    for (const auto& [id, element] : base_.elements())
        if (!project_.find(id))
            d.erased.insert(id);
    std::vector<ElementId> open{project_.root()};
    while (!open.empty()) {
        const Element& element = project_.get(open.back());
        open.pop_back();
        const Element* before = base_.find(element.id);
        if (!before)
            d.created.push_back(element.id);
        else if (*before != element)
            d.changed.push_back(element.id);
        open.insert(open.end(), element.children.begin(), element.children.end());
    }
    return d;
}

std::vector<ElementId> ProjectDraft::conflicts(const Project& target) const {
    const Difference d = difference();
    std::set<ElementId> found;
    const auto compare = [&](ElementId id) {
        const Element* before = base_.find(id);
        const Element* now = target.find(id);
        if (!now || !before || *now != *before)
            found.insert(id);
    };
    for (const ElementId id : d.changed)
        compare(id);
    for (const ElementId id : d.erased)
        compare(id);
    for (const ElementId id : elementsErasedWith(target, d.erased)) // attached to them meanwhile
        if (!d.erased.contains(id))
            found.insert(id);
    const auto references = [&](ElementId from) {
        std::set<ElementId> old;
        if (const Element* before = base_.find(from))
            visitReferences(*before, [&](const char*, ElementId id) { old.insert(id); });
        visitReferences(project_.get(from), [&](const char*, ElementId id) {
            if (!old.contains(id) && base_.find(id) && !target.find(id))
                found.insert(id);
        });
    };
    for (const ElementId id : d.changed)
        references(id);
    for (const ElementId id : d.created) {
        references(id);
        const ElementId owner = project_.get(id).owner;
        if (base_.find(owner) && !target.find(owner))
            found.insert(owner);
    }
    return {found.begin(), found.end()};
}

bool ProjectDraft::apply(Project& target, CommandStack& stack, const char* labelKey,
                         const std::function<void(Transaction&)>& prepare) {
    if (!isChanged() || !conflicts(target).empty())
        return false;
    const Difference d = difference();
    std::map<ElementId, ElementId> ids;
    const auto mapped = [&](ElementId id) {
        const auto it = ids.find(id);
        return it == ids.end() ? id : it->second;
    };

    stack.breakMerge();
    Transaction tx(target);
    // First what may leave an element that is going to be erased.
    for (const ElementId id : d.created)
        ids[id] = tx.create(project_.get(id).kind, mapped(project_.get(id).owner)).id;
    for (const ElementId id : d.changed)
        if (const ElementId owner = mapped(project_.get(id).owner); owner && owner != target.get(id).owner)
            tx.move(id, owner);
    eraseElements(tx, d.erased);

    const auto write = [&](ElementId id) {
        const Element& from = project_.get(id);
        const ElementId to = mapped(id);
        Element& element = tx.edit(to);
        element.name = from.name;
        element.visibility = from.visibility;
        element.stereotype = from.stereotype;
        element.documentation = from.documentation;
        element.externalId = from.externalId;
        element.data = from.data;
        editReferences(element.data, [&](ElementId& reference) { reference = mapped(reference); });
        for (std::size_t i = 0; i < from.children.size(); ++i) {
            const ElementId child = mapped(from.children[i]);
            const std::vector<ElementId>& now = target.get(to).children;
            if (i >= now.size() || now[i] != child)
                tx.move(child, to, i);
        }
    };
    for (const ElementId id : d.created)
        write(id);
    for (const ElementId id : d.changed)
        write(id);
    prepare(tx);
    tx.commit(stack, labelKey);

    base_ = target;
    project_ = target;
    stack_.clear();
    ids_ = std::move(ids);
    return true;
}

ElementId ProjectDraft::applied(ElementId id) const {
    const auto it = ids_.find(id);
    return it == ids_.end() ? id : it->second;
}

} // namespace kuml
