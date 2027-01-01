#include "diagrams/state/state_model.h"

#include <algorithm>
#include <set>

namespace kuml::state {

namespace {

// From the outermost owner down to the element itself.
std::vector<ElementId> pathTo(const Project& project, ElementId id) {
    std::vector<ElementId> path;
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        path.push_back(e->id);
    std::reverse(path.begin(), path.end());
    return path;
}

template <class Matches>
std::vector<ElementId> transitionsWhere(const Project& project, Matches&& matches) {
    std::vector<ElementId> result;
    for (const auto& [id, value] : project.elements()) {
        const Element& element = value; // GCC 12 does not know the type of `value` in a template
        if (const auto* t = element.tryAs<TransitionData>(); t && matches(*t))
            result.push_back(id);
    }
    return result;
}

bool isRegion(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element && element->kind == ElementKind::Region;
}

} // namespace

bool isVertex(const Element* element) {
    return element && (element->kind == ElementKind::State || element->kind == ElementKind::FinalState ||
                       element->kind == ElementKind::Pseudostate);
}

bool isPseudostate(const Element* element, PseudostateKind kind) {
    const auto* data = element ? element->tryAs<PseudostateData>() : nullptr;
    return data && data->kind == kind;
}

bool isConnectionPoint(const Element* element) {
    return isPseudostate(element, PseudostateKind::EntryPoint) || isPseudostate(element, PseudostateKind::ExitPoint);
}

bool canHaveRegions(const Element* element) {
    if (!element || element->kind != ElementKind::State)
        return false;
    const auto* data = element->tryAs<StateData>();
    return data && !data->submachine;
}

ElementId machineOf(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->kind == ElementKind::StateMachine)
            return e->id;
    return {};
}

std::vector<ElementId> regionsOf(const Project& project, ElementId owner) {
    std::vector<ElementId> regions;
    if (const Element* element = project.find(owner))
        for (const ElementId child : element->children)
            if (isRegion(project, child))
                regions.push_back(child);
    return regions;
}

bool isInside(const Project& project, ElementId id, ElementId ancestor) {
    const Element* element = project.find(id);
    for (const Element* e = element ? project.find(element->owner) : nullptr; e; e = project.find(e->owner))
        if (e->id == ancestor)
            return true;
    return false;
}

bool areOrthogonal(const Project& project, ElementId a, ElementId b) {
    const std::vector<ElementId> first = pathTo(project, a);
    const std::vector<ElementId> second = pathTo(project, b);
    for (std::size_t i = 0; i < first.size() && i < second.size(); ++i)
        if (first[i] != second[i])
            return isRegion(project, first[i]) && isRegion(project, second[i]);
    return false;
}

ElementId commonRegion(const Project& project, ElementId source, ElementId target) {
    const std::vector<ElementId> first = pathTo(project, source);
    const std::vector<ElementId> second = pathTo(project, target);
    ElementId common;
    for (std::size_t i = 0; i < first.size() && i < second.size() && first[i] == second[i]; ++i)
        if (isRegion(project, first[i]))
            common = first[i];
    if (common)
        return common;
    // A connection point of the state machine lies in no region at all.
    for (const auto* path : {&second, &first})
        for (const ElementId id : *path)
            if (isRegion(project, id))
                return id;
    const std::vector<ElementId> regions = regionsOf(project, machineOf(project, source));
    return regions.empty() ? ElementId{} : regions.front();
}

bool canBeLocal(const Project& project, ElementId source, ElementId target) {
    const Element* from = project.find(source);
    if (isPseudostate(from, PseudostateKind::EntryPoint))
        return true;
    return from && from->kind == ElementKind::State && isInside(project, target, source);
}

std::vector<ElementId> outgoing(const Project& project, ElementId vertex) {
    return transitionsWhere(project, [&](const TransitionData& t) { return t.source == vertex; });
}

std::vector<ElementId> incoming(const Project& project, ElementId vertex) {
    return transitionsWhere(project, [&](const TransitionData& t) { return t.target == vertex; });
}

std::vector<ElementId> internalTransitions(const Project& project, const Element& state) {
    // This runs for every state in every frame. A transition belongs to a region
    // around its ends (14.2.3.8.5), so only those are searched.
    std::vector<ElementId> result;
    const auto search = [&](const Element& region) {
        for (const ElementId id : region.children) {
            const Element* child = project.find(id);
            const auto* t = child ? child->tryAs<TransitionData>() : nullptr;
            if (t && t->kind == TransitionKind::Internal && t->source == state.id && t->target == state.id)
                result.push_back(id);
        }
    };
    for (const Element* e = project.find(state.owner); e; e = project.find(e->owner))
        if (e->kind == ElementKind::Region)
            search(*e);
        else if (e->kind == ElementKind::StateMachine)
            break;
    for (const ElementId region : regionsOf(project, state.id))
        search(project.get(region));
    return result;
}

bool usesMachine(const Project& project, ElementId machine, ElementId other) {
    std::set<ElementId> seen;
    std::vector<ElementId> open{machine};
    while (!open.empty()) {
        const Element* element = project.find(open.back());
        open.pop_back();
        if (!element || !seen.insert(element->id).second)
            continue;
        if (element->id == other)
            return true;
        open.insert(open.end(), element->children.begin(), element->children.end());
        if (const auto* data = element->tryAs<StateData>())
            open.push_back(data->submachine);
    }
    return false;
}

std::string freeName(const Project& project, ElementId machine, const std::string& base) {
    std::set<std::string> used;
    for (const auto& [id, element] : project.elements())
        if (isVertex(&element) && isInside(project, id, machine))
            used.insert(element.name);
    for (int i = 1;; ++i)
        if (std::string name = base + ' ' + std::to_string(i); !used.contains(name))
            return name;
}

void adaptTransition(Transaction& tx, ElementId id) {
    const Project& project = tx.project();
    const Element* element = project.find(id);
    const auto* data = element ? element->tryAs<TransitionData>() : nullptr;
    if (!data || !isVertex(project.find(data->source)) || !isVertex(project.find(data->target)))
        return;
    const bool local = canBeLocal(project, data->source, data->target);
    TransitionKind kind = data->kind;
    if (kind == TransitionKind::Local && !local)
        kind = TransitionKind::External;
    if (kind == TransitionKind::Internal && data->source != data->target)
        kind = TransitionKind::External;
    // An entry point cannot be the source of an external transition (14.5.11.8).
    if (kind == TransitionKind::External && isPseudostate(project.find(data->source), PseudostateKind::EntryPoint))
        kind = TransitionKind::Local;
    const ElementId region = commonRegion(project, data->source, data->target);
    if (kind != data->kind)
        tx.edit(id).as<TransitionData>().kind = kind;
    if (region && region != project.get(id).owner)
        tx.move(id, region);
}

} // namespace kuml::state
