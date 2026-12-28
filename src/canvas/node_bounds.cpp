#include "canvas/node_bounds.h"

#include "canvas/node_edit.h"
#include "canvas/route.h"

#include <algorithm>
#include <set>
#include <utility>

namespace kuml {

namespace {

DescribeNode describer(const Project& project, const DiagramType& type) {
    return [&](const NodeView& node) { return type.describe(project, node); };
}

} // namespace

bool setNodeBounds(Transaction& tx, DiagramId diagram, const DiagramType& type, const NodeBounds& bounds) {
    const Project& project = tx.project();
    const Diagram& before = project.get(diagram);
    std::map<ViewId, std::vector<Vec2>> bends;
    for (const auto& [id, edge] : before.edges) {
        const auto source = before.nodes.find(edge.source);
        const auto target = before.nodes.find(edge.target);
        if (source == before.nodes.end() || target == before.nodes.end() ||
            (!bounds.contains(edge.source) && !bounds.contains(edge.target)) ||
            type.fixedRoute(project, before, edge))
            continue;
        const auto outline = [&](const NodeView& node) {
            return NodeOutline{node.bounds, type.describe(project, node).shape};
        };
        const auto moved = [&](const NodeView& node, NodeOutline o) {
            if (const auto it = bounds.find(node.id); it != bounds.end())
                o.bounds = it->second;
            return o;
        };
        const EdgeShape shape{outline(source->second), outline(target->second), edge.source == edge.target,
                              edge.style, edge.bends};
        bends[id] = followNodes(shape, moved(source->second, shape.source), moved(target->second, shape.target));
    }

    bool changed = false;
    for (const auto& [id, rect] : bounds) {
        const auto it = before.nodes.find(id);
        if (it == before.nodes.end() || it->second.bounds == rect)
            continue;
        tx.edit(diagram).nodes.at(id).bounds = rect;
        changed = true;
    }
    if (changed)
        for (auto& [id, points] : bends)
            tx.edit(diagram).edges.at(id).bends = std::move(points);
    return changed;
}

bool fitNodes(Transaction& tx, DiagramId diagram, const DiagramType& type, const ITextMeasurer& measurer,
              const std::vector<ViewId>& nodes) {
    const Project& project = tx.project();
    const Diagram& view = project.get(diagram);
    bool changed = setNodeBounds(tx, diagram, type, fitToContent(view, nodes, describer(project, type), measurer));
    std::vector<ViewId> manual;
    const auto check = [&](const NodeView& node) {
        if (!node.autoSize)
            manual.push_back(node.id);
    };
    if (nodes.empty())
        for (const auto& [id, node] : view.nodes)
            check(node);
    for (const ViewId id : nodes)
        if (const auto it = view.nodes.find(id); it != view.nodes.end())
            check(it->second);
    for (const ViewId id : manual)
        tx.edit(diagram).nodes.at(id).autoSize = true;
    return changed || !manual.empty();
}

namespace {

// The touched elements and everything that contains one of them.
std::set<ElementId> touchedWithOwners(const Transaction& tx) {
    const Project& project = tx.project();
    std::set<ElementId> touched;
    for (const ElementId id : tx.touchedElements())
        for (const Element* e = project.find(id); e && touched.insert(e->id).second;)
            e = project.find(e->owner);
    return touched;
}

} // namespace

bool refitNodes(Transaction& tx, DiagramId diagram, const DiagramType& type, const ITextMeasurer& measurer) {
    const Project& project = tx.project();
    const Diagram& view = project.get(diagram);
    std::vector<ViewId> automatic;
    for (const auto& [id, node] : view.nodes)
        if (node.autoSize)
            automatic.push_back(id);
    if (automatic.empty()) // would mean all nodes
        return false;
    const std::set<ElementId> touched = touchedWithOwners(tx); // the text of a class includes its attributes
    NodeBounds bounds = fitToContent(view, automatic, describer(project, type), measurer);
    for (auto& [id, rect] : bounds) {
        const NodeView& node = view.nodes.at(id);
        if (!touched.contains(node.element) || type.describe(project, node).isContainer)
            rect = unite(rect, node.bounds);
    }
    return setNodeBounds(tx, diagram, type, bounds);
}

bool refitNodes(Transaction& tx, const DiagramTypeRegistry& types, const ITextMeasurer& measurer) {
    std::vector<DiagramId> diagrams;
    for (const auto& [id, diagram] : tx.project().diagrams())
        diagrams.push_back(id);
    bool changed = false;
    for (const DiagramId id : diagrams)
        if (const DiagramType* type = types.find(tx.project().get(id).kind))
            changed |= refitNodes(tx, id, *type, measurer);
    return changed;
}

void updateDiagrams(Transaction& tx, const DiagramTypeRegistry& types, const ITextMeasurer& measurer) {
    refitNodes(tx, types, measurer);
    const std::set<ElementId> elements = touchedWithOwners(tx);
    std::set<DiagramId> concerned = tx.touchedDiagrams();
    for (const auto& [id, diagram] : tx.project().diagrams()) {
        const auto shown = [&](const auto& view) { return elements.contains(view.second.element); };
        if (elements.contains(diagram.context) || std::ranges::any_of(diagram.nodes, shown) ||
            std::ranges::any_of(diagram.edges, shown))
            concerned.insert(id);
    }
    for (const DiagramId id : concerned)
        if (const Diagram* diagram = tx.project().find(id)) // may have been deleted
            if (const DiagramType* type = types.find(diagram->kind))
                type->normalize(tx, id);
}

bool arrangeNodes(Transaction& tx, DiagramId diagram, const DiagramType& type, const ITextMeasurer& measurer) {
    const Project& project = tx.project();
    const ArrangeResult result = arrange(project.get(diagram), {&project, describer(project, type), &measurer});
    bool changed = false;
    for (const auto& [id, bounds] : result.nodes) {
        tx.edit(diagram).nodes.at(id).bounds = bounds;
        changed = true;
    }
    for (const auto& [id, bends] : result.bends) {
        tx.edit(diagram).edges.at(id).bends = bends;
        changed = true;
    }
    return changed;
}

} // namespace kuml
