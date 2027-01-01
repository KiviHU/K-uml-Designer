#include "core/command/merge.h"

#include "core/command/model_edits.h"
#include "core/model/fields.h"

#include <utility>

namespace kuml {

namespace {

bool isPredefined(const Project& project, const Element& element) {
    return element.kind == ElementKind::PrimitiveType && element.owner == project.root() &&
           element.externalId.empty() && element.children.empty();
}

ElementId predefined(const Project& project, const std::string& name) {
    for (const ElementId id : project.get(project.root()).children)
        if (const Element& element = project.get(id); element.name == name && isPredefined(project, element))
            return id;
    return {};
}

} // namespace

std::set<ElementId> elementsNeededBy(const Project& project, const std::set<DiagramId>& diagrams) {
    std::set<ElementId> needed;
    std::vector<ElementId> open;
    const auto need = [&](ElementId id) {
        if (project.find(id) && needed.insert(id).second)
            open.push_back(id);
    };
    for (const DiagramId id : diagrams) {
        const Diagram* diagram = project.find(id);
        if (!diagram)
            continue;
        need(diagram->context);
        for (const auto& [view, node] : diagram->nodes)
            need(node.element);
        for (const auto& [view, edge] : diagram->edges)
            need(edge.element);
    }
    while (!open.empty()) {
        const Element& element = project.get(open.back());
        open.pop_back();
        need(element.owner);
        if (element.kind != ElementKind::Package)
            for (const ElementId child : element.children)
                need(child);
        visitReferences(element, [&](const char*, ElementId id) { need(id); });
    }
    return needed;
}

MergeResult mergeProject(Transaction& tx, const Project& source, const std::set<DiagramId>& diagrams,
                         const std::string& name) {
    const Project& target = tx.project();
    bool all = true;
    for (const auto& [id, diagram] : source.diagrams())
        all = all && diagrams.contains(id);
    const std::set<ElementId> needed = all ? std::set<ElementId>{} : elementsNeededBy(source, diagrams);

    MergeResult result;
    result.package =
        tx.create(ElementKind::Package, target.root(), freeChildName(target, target.root(), name)).id;
    std::map<ElementId, ElementId> ids{{source.root(), result.package}};
    const auto mapped = [&](ElementId id) {
        const auto it = ids.find(id);
        return it == ids.end() ? ElementId{} : it->second;
    };

    // Owners first, and children in their order.
    std::vector<ElementId> copied;
    std::vector<ElementId> open{source.root()};
    while (!open.empty()) {
        const ElementId owner = open.back();
        open.pop_back();
        for (const ElementId id : source.get(owner).children) {
            const Element& from = source.get(id);
            if (!all && !needed.contains(id))
                continue;
            if (isPredefined(source, from))
                if (const ElementId known = predefined(target, from.name)) {
                    ids[id] = known;
                    continue;
                }
            ids[id] = tx.create(from.kind, mapped(owner), from.name).id;
            copied.push_back(id);
            open.push_back(id);
        }
    }
    for (const ElementId id : copied) {
        const Element& from = source.get(id);
        Element& to = tx.edit(mapped(id));
        to.visibility = from.visibility;
        to.stereotype = from.stereotype;
        to.documentation = from.documentation;
        to.externalId = from.externalId;
        to.data = from.data;
        editReferences(to.data, [&](ElementId& reference) { reference = mapped(reference); });
    }

    for (const auto& [id, from] : source.diagrams()) {
        if (!diagrams.contains(id))
            continue;
        const ElementId context = mapped(from.context);
        const DiagramId copy = tx.createDiagram(from.kind, context ? context : result.package, from.name).id;
        tx.edit(copy).leftToRight = from.leftToRight;
        std::map<ViewId, ViewId>& views = result.views[copy];
        for (const auto& [view, node] : from.nodes) {
            NodeView& added = tx.addNode(copy, mapped(node.element), node.bounds);
            added.autoSize = node.autoSize;
            views[view] = added.id;
        }
        const auto mappedView = [&](ViewId view) {
            const auto it = views.find(view);
            return it == views.end() ? ViewId{} : it->second;
        };
        for (const auto& [view, node] : from.nodes)
            tx.edit(copy).nodes.at(mappedView(view)).parent = mappedView(node.parent);
        for (const auto& [view, edge] : from.edges) {
            EdgeView& added = tx.addEdge(copy, mapped(edge.element), mappedView(edge.source), mappedView(edge.target));
            added.style = edge.style;
            added.bends = edge.bends;
            added.labels = edge.labels;
            views[view] = added.id;
        }
        result.diagrams.push_back(copy);
    }
    return result;
}

} // namespace kuml
