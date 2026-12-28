#include "validate/rules/class/class_rules.h"

namespace kuml {

std::optional<std::array<const Element*, 2>> memberEnds(const Project& project, const Element& association) {
    const auto* data = association.tryAs<AssociationData>();
    if (!data)
        return std::nullopt;
    const std::array<const Element*, 2> ends{project.find(data->memberEnds[0]), project.find(data->memberEnds[1])};
    for (const Element* end : ends)
        if (!end || !end->tryAs<PropertyData>())
            return std::nullopt;
    return ends;
}

std::string labelOf(const Project& project, ElementId id) {
    // The ownership tree is always intact, so this ends.
    for (const Element* e = project.find(id); e && e->owner; e = project.find(e->owner)) {
        if (!e->name.empty())
            return e->name;
        if (const auto ends = memberEnds(project, *e)) {
            const Element* first = project.find((*ends)[0]->as<PropertyData>().type);
            const Element* second = project.find((*ends)[1]->as<PropertyData>().type);
            if (first && second && !first->name.empty() && !second->name.empty())
                return first->name + " – " + second->name;
        }
        const Element* owner = project.find(e->owner);
        if (owner && owner->kind == ElementKind::Package)
            break; // its name would be misleading
    }
    return "#" + std::to_string(id.value);
}

void registerClassRules(RuleRegistry& registry) {
    registerGeneralizationRules(registry);
    registerAssociationRules(registry);
    registerMemberRules(registry);
}

} // namespace kuml
