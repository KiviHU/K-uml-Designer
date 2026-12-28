#pragma once

#include "core/model/element.h"
#include "core/view/diagram.h"

#include <cstdint>
#include <map>

namespace kuml {

// Everything a .kuml file contains. Read it freely; change it only through a
// Transaction (core/command/transaction.h), otherwise undo breaks.
class Project {
public:
    // An empty project: a root package plus the UML primitive types
    // (String, Integer, Boolean, Real, UnlimitedNatural).
    static Project create();

    ElementId root() const { return root_; }
    const Element* find(ElementId id) const;
    const Diagram* find(DiagramId id) const;
    const Element& get(ElementId id) const; // throws std::out_of_range
    const Diagram& get(DiagramId id) const; // throws std::out_of_range

    const std::map<ElementId, Element>& elements() const { return elements_; }
    const std::map<DiagramId, Diagram>& diagrams() const { return diagrams_; }

    // For loaders: builds a project from complete data. Throws
    // std::invalid_argument if the ownership tree is inconsistent.
    static Project assemble(ElementId root, std::map<ElementId, Element> elements,
                            std::map<DiagramId, Diagram> diagrams);

    // Compares content; the id counter is not part of it.
    friend bool operator==(const Project& a, const Project& b) {
        return a.root_ == b.root_ && a.elements_ == b.elements_ && a.diagrams_ == b.diagrams_;
    }

private:
    friend class Transaction;
    friend class Edit;

    std::map<ElementId, Element> elements_; // ordered, so files are deterministic
    std::map<DiagramId, Diagram> diagrams_;
    ElementId root_;
    std::uint64_t nextId_ = 1; // shared by elements, views and diagrams, never reused
};

} // namespace kuml
