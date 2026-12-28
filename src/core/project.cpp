#include "core/project.h"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace kuml {

Project Project::create() {
    Project p;
    Element root;
    root.id = p.root_ = ElementId{p.nextId_++};
    root.kind = ElementKind::Package;
    root.name = "Model";
    root.data = defaultData(root.kind);
    for (const char* name : {"String", "Integer", "Boolean", "Real", "UnlimitedNatural"}) {
        Element type;
        type.id = ElementId{p.nextId_++};
        type.kind = ElementKind::PrimitiveType;
        type.owner = root.id;
        type.name = name;
        type.data = defaultData(type.kind);
        root.children.push_back(type.id);
        p.elements_.emplace(type.id, std::move(type));
    }
    p.elements_.emplace(root.id, std::move(root));
    return p;
}

const Element* Project::find(ElementId id) const {
    const auto it = elements_.find(id);
    return it == elements_.end() ? nullptr : &it->second;
}

const Diagram* Project::find(DiagramId id) const {
    const auto it = diagrams_.find(id);
    return it == diagrams_.end() ? nullptr : &it->second;
}

const Element& Project::get(ElementId id) const { return elements_.at(id); }
const Diagram& Project::get(DiagramId id) const { return diagrams_.at(id); }

Project Project::assemble(ElementId root, std::map<ElementId, Element> elements,
                          std::map<DiagramId, Diagram> diagrams) {
    const auto fail = [](const char* what) { throw std::invalid_argument(what); };

    const auto rootIt = elements.find(root);
    if (rootIt == elements.end() || rootIt->second.owner)
        fail("the root element is missing or has an owner");

    // Every element must be reachable from the root exactly once. This also
    // rules out ownership cycles. Iterative, because the input is untrusted.
    std::set<ElementId> seen{root};
    std::vector<ElementId> open{root};
    while (!open.empty()) {
        const ElementId id = open.back();
        open.pop_back();
        for (const ElementId child : elements.at(id).children) {
            const auto it = elements.find(child);
            if (it == elements.end() || it->second.owner != id)
                fail("a child is missing or has a different owner");
            if (!seen.insert(child).second)
                fail("an element is owned more than once");
            open.push_back(child);
        }
    }
    if (seen.size() != elements.size())
        fail("an element is not reachable from the root");

    Project p;
    p.root_ = root;
    std::uint64_t last = 0;
    for (const auto& [id, element] : elements) {
        if (!id || element.id != id)
            fail("an element id does not match its key");
        if (element.data.index() != defaultData(element.kind).index())
            fail("element data does not match its kind");
        last = std::max(last, id.value);
    }
    for (const auto& [id, diagram] : diagrams) {
        if (!id || diagram.id != id)
            fail("a diagram id does not match its key");
        last = std::max(last, id.value);
        for (const auto& [viewId, node] : diagram.nodes) {
            if (!viewId || node.id != viewId)
                fail("a node id does not match its key");
            last = std::max(last, viewId.value);
        }
        for (const auto& [viewId, edge] : diagram.edges) {
            if (!viewId || edge.id != viewId)
                fail("an edge id does not match its key");
            last = std::max(last, viewId.value);
        }
    }
    p.elements_ = std::move(elements);
    p.diagrams_ = std::move(diagrams);
    p.nextId_ = last + 1;
    return p;
}

} // namespace kuml
