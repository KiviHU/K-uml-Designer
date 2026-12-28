#include "validate/rules/sequence/interactions.h"

namespace kuml {

Timelines::Timelines(const Project& project) {
    for (const auto& [id, interaction] : project.elements()) {
        if (interaction.kind != ElementKind::Interaction)
            continue;
        std::vector<ElementId> open{id}; // depth first, in the order of the children
        while (!open.empty()) {
            const Element* element = project.find(open.back());
            open.pop_back();
            if (!element || (element->id != id && element->kind == ElementKind::Interaction))
                continue; // a nested interaction has its own time
            if (const auto* event = element->tryAs<OccurrenceData>()) {
                order_.emplace(element->id, order_.size());
                events_[event->covered].push_back(element->id);
            }
            open.insert(open.end(), element->children.rbegin(), element->children.rend());
        }
    }
}

bool Timelines::isBefore(ElementId a, ElementId b) const {
    const auto first = order_.find(a);
    const auto second = order_.find(b);
    return first != order_.end() && second != order_.end() && first->second < second->second;
}

const std::vector<ElementId>& Timelines::eventsOn(ElementId lifeline) const {
    static const std::vector<ElementId> none;
    const auto it = events_.find(lifeline);
    return it == events_.end() ? none : it->second;
}

ElementId enclosingFragment(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    for (element = element ? project.find(element->owner) : nullptr; element; element = project.find(element->owner))
        if (element->kind == ElementKind::Interaction || element->kind == ElementKind::InteractionOperand)
            return element->id;
    return {};
}

bool isInside(const Project& project, ElementId id, ElementId container) {
    for (const Element* element = project.find(id); element; element = project.find(element->owner))
        if (element->id == container)
            return true;
    return false;
}

} // namespace kuml
