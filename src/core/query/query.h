#pragma once

// Read-only questions about the model, shared by the UI and the validator.
// Implemented by task A.

#include "core/project.h"

#include <string>
#include <vector>

namespace kuml {

// Direct superclasses, and all of them without duplicates. Safe with cyclic
// models, which the user can create while editing: a class on a cycle is then
// among its own generals (9.9.4). For many classifiers at once use Hierarchy
// (core/query/hierarchy.h).
std::vector<ElementId> directGenerals(const Project& project, ElementId classifier);
std::vector<ElementId> allGenerals(const Project& project, ElementId classifier);

// The operations an object of class `sender` may call on an object of class
// `receiver`, following PLAN.md 3.2: own, inherited and realised operations,
// filtered by visibility; an overridden operation appears once.
std::vector<ElementId> accessibleOperations(const Project& project, ElementId sender, ElementId receiver);

// The class behind a lifeline (lifeline -> represents -> type), or empty.
ElementId lifelineClass(const Project& project, ElementId lifeline);

// Everything that refers to an element, for "Show usages" and safe deletion.
struct Usages {
    std::vector<ElementId> elements;
    std::vector<DiagramId> diagrams;
};
Usages findUsages(const Project& project, ElementId element);

// UML text notation: 9.5.4 for properties, 9.6.4 for operations, 7.5.4 for
// multiplicities, 14.2.4 for transitions.
std::string toUmlText(const Project& project, ElementId element);
std::string toUmlText(const Multiplicity& multiplicity);

// "Package::Class" without the root package, whose own result is empty.
std::string qualifiedName(const Project& project, ElementId element);

} // namespace kuml
