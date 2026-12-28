#pragma once

#include "core/project.h"

#include <map>
#include <vector>

namespace kuml {

// The generalization and realization links of a whole project, collected in one
// pass. Use it instead of allGenerals() when asking about many classifiers. It
// is a snapshot: build a new one after a change.
class Hierarchy {
public:
    explicit Hierarchy(const Project& project);

    // Without duplicates and without targets that do not exist.
    const std::vector<ElementId>& directGenerals(ElementId classifier) const;
    const std::vector<ElementId>& directInterfaces(ElementId classifier) const;

    // Nearest first. Contains the classifier itself only if it is part of a
    // generalization cycle (compare 9.9.4, no_cycles_in_generalization).
    std::vector<ElementId> allGenerals(ElementId classifier) const;

    // All generals, then every interface realised by the classifier or by one of
    // them, with the generals of those interfaces. Never the classifier itself.
    std::vector<ElementId> allSupertypes(ElementId classifier) const;

private:
    using Links = std::map<ElementId, std::vector<ElementId>>;
    Links generals_;
    Links interfaces_;
};

} // namespace kuml
