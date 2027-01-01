#pragma once

#include "../../core/builder.h"
#include "../recording_painter.h"
#include "canvas/node_bounds.h"
#include "canvas/node_edit.h"
#include "core/command/model_edits.h"
#include "diagrams/activity/activity_diagram.h"
#include "diagrams/activity/activity_model.h"
#include "diagrams/activity/lanes.h"

#include <set>
#include <string>

namespace kuml::test {

// An empty activity with its diagram, edited the way the canvas does it.
struct ActivityEditor : Builder {
    using K = ElementKind;
    ActivityDiagramType type;
    FixedTextMeasurer measurer;
    ElementId activity;
    DiagramId diagram;

    ActivityEditor() {
        activity = add(K::Activity, root(), "Checkout");
        diagram = addDiagram();
    }
    DiagramId addDiagram() {
        return change([&](Transaction& tx) { return tx.createDiagram(DiagramKind::Activity, activity, "Checkout").id; });
    }

    const Diagram& view() const { return project.get(diagram); }
    const NodeView& node(ViewId id) const { return view().nodes.at(id); }
    const Rect& bounds(ViewId id) const { return node(id).bounds; }
    ElementId idOf(ViewId id) const {
        const auto it = view().nodes.find(id);
        return it != view().nodes.end() ? it->second.element : view().edges.at(id).element;
    }
    const Element& elementOf(ViewId id) const { return project.get(idOf(id)); }
    const std::vector<ElementId>& nodesOf(ViewId lane) const { return elementOf(lane).as<PartitionData>().nodes; }

    // One step on the canvas.
    template <class F> auto step(F&& f) {
        return change([&](Transaction& tx) {
            const auto result = f(tx);
            refitNodes(tx, diagram, type, measurer);
            type.normalize(tx, diagram);
            return result;
        });
    }
    ViewId containerAt(Vec2 at, ViewId without = {}) const {
        const std::set<ViewId> skipped = withDescendants(view(), {without});
        ViewId result;
        for (const ViewId id : drawingOrder(view()))
            if (!skipped.contains(id) && bounds(id).contains(at) && type.describe(project, node(id)).isContainer)
                result = id;
        return result;
    }
    ViewId place(const std::string& tool, Vec2 at) {
        return step([&](Transaction& tx) {
            return type.createNode(tx, diagram, "activity." + tool, at, containerAt(at));
        });
    }
    bool allowed(ViewId source, ViewId target, const std::string& tool = "control_flow") const {
        return type.canConnect(project, view(), {"activity." + tool, source, target, {}, {}});
    }
    ViewId connect(ViewId source, ViewId target, const std::string& tool = "control_flow") {
        return step([&](Transaction& tx) {
            return type.createEdge(tx, diagram, {"activity." + tool, source, target, {}, {}});
        });
    }
    ViewId drop(ElementId element, Vec2 at) {
        return step([&](Transaction& tx) { return type.dropElement(tx, diagram, element, at); });
    }
    // Drags a node with everything in it and drops it with its corner at `to`.
    bool dragTo(ViewId id, Vec2 to) {
        return change([&](Transaction& tx) {
            Vec2 shift = to - bounds(id).pos;
            const std::set<ViewId> nodes = withDescendants(view(), {id});
            const auto along = type.dragCompanions(project, view(), nodes, shift);
            for (const ViewId moved : nodes)
                tx.edit(diagram).nodes.at(moved).bounds.pos = bounds(moved).pos + shift;
            for (const ViewId moved : along.nodes)
                tx.edit(diagram).nodes.at(moved).bounds.pos = bounds(moved).pos + along.shift;
            type.normalize(tx, diagram);
            const ViewId parent = containerAt(to + Vec2{10, 10}, id); // the mouse
            const bool changed = parent != node(id).parent && type.reparent(tx, diagram, id, parent);
            type.normalize(tx, diagram);
            return changed;
        });
    }
    // Drags one of the edges of a node.
    void resizeTo(ViewId id, Rect to) {
        change([&](Transaction& tx) {
            NodeView& view = tx.edit(diagram).nodes.at(id);
            view.bounds = to;
            view.autoSize = false;
            type.normalize(tx, diagram);
            return true;
        });
    }
    MenuAction menu(ViewId id, const std::string& key) const {
        for (MenuAction& action : type.menuActions(project, view(), id))
            if (action.labelKey == key || action.labelKey == "diagram_activity.menu." + key)
                return std::move(action);
        return {{}, nullptr, false};
    }
    bool choose(ViewId id, const std::string& key) {
        const MenuAction action = menu(id, key);
        return action.enabled && step([&](Transaction& tx) { return action.apply(tx); });
    }
    void fit() {
        change([&](Transaction& tx) {
            fitNodes(tx, diagram, type, measurer, {});
            type.normalize(tx, diagram);
            return true;
        });
    }
    RecordingPainter draw(ViewId id) const {
        RecordingPainter painter;
        type.drawNode(painter, project, view(), node(id));
        return painter;
    }
    std::vector<std::string> textOf(ViewId id) const {
        std::vector<std::string> result;
        for (const auto& text : draw(id).texts)
            result.push_back(text.text);
        return result;
    }
    // Whether normalize() has nothing left to do.
    bool isTidy() {
        const Project before = project;
        Transaction tx(project);
        type.normalize(tx, diagram);
        return project == before;
    }
};

inline bool encloses(const Rect& outer, const Rect& inner) {
    return outer.contains(inner.min()) && outer.contains(inner.max());
}

} // namespace kuml::test
