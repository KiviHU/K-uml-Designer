#pragma once

#include "core/project.h"

#include <cstddef>
#include <map>
#include <vector>

namespace kuml {

// The time order of all interactions, collected in one pass. Accepts damaged
// models: what lies outside of an interaction simply has no order.
class Timelines {
public:
    explicit Timelines(const Project& project);

    // Compares events of the same interaction; the content of a fragment comes
    // at the place of the fragment.
    bool isBefore(ElementId a, ElementId b) const;
    bool hasOrder(ElementId event) const { return order_.contains(event); }
    // In their order.
    const std::vector<ElementId>& eventsOn(ElementId lifeline) const;

private:
    std::map<ElementId, std::size_t> order_;
    std::map<ElementId, std::vector<ElementId>> events_;
};

// The nearest Interaction or InteractionOperand around an element, or empty.
ElementId enclosingFragment(const Project& project, ElementId element);
bool isInside(const Project& project, ElementId element, ElementId container);

} // namespace kuml
