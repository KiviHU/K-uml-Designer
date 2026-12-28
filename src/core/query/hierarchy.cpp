#include "core/query/hierarchy.h"

#include <algorithm>
#include <set>

namespace kuml {

namespace {

const std::vector<ElementId> kNone;

} // namespace

Hierarchy::Hierarchy(const Project& project) {
    for (const auto& [id, element] : project.elements()) {
        const bool generalization = element.kind == ElementKind::Generalization;
        if (!generalization && element.kind != ElementKind::InterfaceRealization)
            continue;
        const auto& link = element.as<RelationshipData>();
        if (!project.find(link.source) || !project.find(link.target))
            continue;
        auto& targets = (generalization ? generals_ : interfaces_)[link.source];
        if (std::ranges::find(targets, link.target) == targets.end())
            targets.push_back(link.target);
    }
}

const std::vector<ElementId>& Hierarchy::directGenerals(ElementId classifier) const {
    const auto it = generals_.find(classifier);
    return it == generals_.end() ? kNone : it->second;
}

const std::vector<ElementId>& Hierarchy::directInterfaces(ElementId classifier) const {
    const auto it = interfaces_.find(classifier);
    return it == interfaces_.end() ? kNone : it->second;
}

std::vector<ElementId> Hierarchy::allGenerals(ElementId classifier) const {
    std::vector<ElementId> found = directGenerals(classifier);
    std::set<ElementId> seen(found.begin(), found.end());
    for (std::size_t i = 0; i < found.size(); ++i)
        for (const ElementId general : directGenerals(found[i]))
            if (seen.insert(general).second)
                found.push_back(general);
    return found;
}

std::vector<ElementId> Hierarchy::allSupertypes(ElementId classifier) const {
    std::vector<ElementId> found{classifier};
    std::set<ElementId> seen{classifier};
    const auto add = [&](const std::vector<ElementId>& next) {
        for (const ElementId id : next)
            if (seen.insert(id).second)
                found.push_back(id);
    };
    add(allGenerals(classifier));
    for (std::size_t i = 0; i < found.size(); ++i) {
        for (const ElementId realized : directInterfaces(found[i])) {
            add({realized});
            add(allGenerals(realized));
        }
    }
    found.erase(found.begin());
    return found;
}

} // namespace kuml
