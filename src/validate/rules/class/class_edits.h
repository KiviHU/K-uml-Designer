#pragma once

// Changes shared by the quick fixes of the class rules and the class diagram.
// Header only, because the diagram module does not link the validator.

#include "core/command/transaction.h"
#include "validate/rules/common/references.h"

#include <set>
#include <string>
#include <type_traits>
#include <vector>

namespace kuml {

// `base`, or `base` with the first number from 2 that no child of `owner` has.
inline std::string freeChildName(const Project& project, ElementId owner, const std::string& base) {
    std::set<std::string> used;
    if (const Element* element = project.find(owner))
        for (const ElementId id : element->children)
            if (const Element* child = project.find(id))
                used.insert(child->name);
    std::string name = base;
    for (int i = 2; used.contains(name); ++i)
        name = base + std::to_string(i);
    return name;
}

// A class cannot inherit from an interface, but it can realize it.
inline bool canBecomeRealization(const Project& project, ElementId generalization) {
    const Element* element = project.find(generalization);
    if (!element || element->kind != ElementKind::Generalization)
        return false;
    const auto& link = element->as<RelationshipData>();
    const Element* source = project.find(link.source);
    const Element* target = project.find(link.target);
    return source && target && source->kind == ElementKind::Class && target->kind == ElementKind::Interface;
}

// Replaces the generalization by an interface realization, in the model and on
// all diagrams. Uses the existing realization if there is one. Returns false,
// and changes nothing, if it is not one between a class and an interface.
inline bool convertToRealization(Transaction& tx, ElementId generalization) {
    const Project& project = tx.project();
    if (!canBecomeRealization(project, generalization))
        return false;
    const Element old = project.get(generalization);
    const RelationshipData link = old.as<RelationshipData>();

    ElementId realization;
    for (const auto& [id, element] : project.elements())
        if (element.kind == ElementKind::InterfaceRealization && element.as<RelationshipData>() == link)
            realization = id;
    if (!realization) {
        Element& created = tx.create(ElementKind::InterfaceRealization, link.source, old.name);
        created.visibility = old.visibility;
        created.stereotype = old.stereotype;
        created.documentation = old.documentation;
        created.as<RelationshipData>() = link;
        realization = created.id;
    }

    // Comments and other elements that refer to the line.
    std::vector<ElementId> referring;
    for (const auto& [id, element] : project.elements()) {
        bool refers = false;
        forEachReference(element.data, [&](const char*, const auto& reference) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(reference)>, ElementId>) {
                refers = refers || reference == generalization;
            } else {
                for (const ElementId target : reference)
                    refers = refers || target == generalization;
            }
        });
        if (refers)
            referring.push_back(id);
    }
    for (const ElementId id : referring)
        forEachReference(tx.edit(id).data, [&](const char*, auto& reference) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(reference)>, ElementId>) {
                if (reference == generalization)
                    reference = realization;
            } else {
                for (ElementId& target : reference)
                    if (target == generalization)
                        target = realization;
            }
        });

    std::vector<DiagramId> diagrams;
    for (const auto& [id, diagram] : project.diagrams())
        for (const auto& [view, edge] : diagram.edges)
            if (edge.element == generalization) {
                diagrams.push_back(id);
                break;
            }
    for (const DiagramId id : diagrams) {
        Diagram& diagram = tx.edit(id);
        bool shown = false;
        for (const auto& [view, edge] : diagram.edges)
            shown = shown || edge.element == realization;
        if (shown)
            std::erase_if(diagram.edges, [&](const auto& entry) { return entry.second.element == generalization; });
        for (auto& [view, edge] : diagram.edges)
            if (edge.element == generalization)
                edge.element = realization;
    }
    tx.eraseSubtree(generalization);
    return true;
}

} // namespace kuml
