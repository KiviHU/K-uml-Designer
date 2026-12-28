#pragma once

#include "../../core/builder.h"
#include "../recording_painter.h"
#include "canvas/node_bounds.h"
#include "canvas/scene.h"
#include "diagrams/state/region_views.h"
#include "diagrams/state/state_diagram.h"
#include "diagrams/state/state_model.h"

#include <functional>
#include <string>

namespace kuml::test {

using K = ElementKind;
using P = PseudostateKind;

// An empty state machine with its diagram, edited the way the canvas does it.
struct Machine : Builder {
    StateDiagramType type;
    FixedTextMeasurer measurer;
    ElementId machine, region;
    DiagramId diagram;

    Machine() {
        machine = add(K::StateMachine, root(), "Machine");
        region = add(K::Region, machine);
        diagram = change([&](Transaction& tx) {
            return tx.createDiagram(DiagramKind::StateMachine, machine, "Machine").id;
        });
    }

    const Diagram& view() const { return project.get(diagram); }
    const NodeView& node(ViewId id) const { return view().nodes.at(id); }
    const Element& elementOf(ViewId id) const {
        const auto it = view().nodes.find(id);
        return project.get(it != view().nodes.end() ? it->second.element : view().edges.at(id).element);
    }
    const TransitionData& transition(ViewId id) const { return elementOf(id).as<TransitionData>(); }

    // The innermost container at a point, as in Canvas::createNode().
    ViewId containerAt(Vec2 at, ViewId without = {}) const {
        const std::set<ViewId> skipped = withDescendants(view(), {without});
        ViewId result;
        for (const ViewId id : drawingOrder(view()))
            if (!skipped.contains(id) && node(id).bounds.contains(at) && type.describe(project, node(id)).isContainer)
                result = id;
        return result;
    }
    ViewId place(const std::string& tool, Vec2 at) {
        return change([&](Transaction& tx) {
            const ViewId id = type.createNode(tx, diagram, tool, at, containerAt(at));
            refitNodes(tx, diagram, type, measurer);
            type.normalize(tx, diagram);
            return id;
        });
    }
    bool allowed(ViewId source, ViewId target) const {
        return type.canConnect(project, view(), {"state.transition", source, target, {}, {}});
    }
    ViewId connect(ViewId source, ViewId target) {
        return change([&](Transaction& tx) {
            const ViewId id = type.createEdge(tx, diagram, {"state.transition", source, target, {}, {}});
            type.normalize(tx, diagram);
            return id;
        });
    }
    ViewId drop(ElementId element, Vec2 at) {
        return change([&](Transaction& tx) {
            const ViewId id = type.dropElement(tx, diagram, element, at);
            refitNodes(tx, diagram, type, measurer);
            type.normalize(tx, diagram);
            return id;
        });
    }
    // Drags a node with everything in it and drops it with its corner at `to`.
    bool dragTo(ViewId id, Vec2 to) {
        return change([&](Transaction& tx) {
            const Vec2 shift = to - node(id).bounds.pos;
            for (const ViewId moved : withDescendants(view(), {id}))
                tx.edit(diagram).nodes.at(moved).bounds.pos = node(moved).bounds.pos + shift;
            type.normalize(tx, diagram);
            const ViewId parent = containerAt(node(id).bounds.center(), id);
            const bool changed = parent != node(id).parent && type.reparent(tx, diagram, id, parent);
            type.normalize(tx, diagram);
            return changed;
        });
    }
    MenuAction menu(ViewId id, const std::string& key) const {
        for (MenuAction& action : type.menuActions(project, view(), id))
            if (action.labelKey == "diagram_state.menu." + key)
                return std::move(action);
        return {{}, nullptr, false};
    }
    bool choose(ViewId id, const std::string& key) {
        const MenuAction action = menu(id, key);
        if (!action.enabled)
            return false;
        return change([&](Transaction& tx) {
            const bool changed = action.apply(tx);
            refitNodes(tx, diagram, type, measurer);
            type.normalize(tx, diagram);
            return changed;
        });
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
};

inline bool contains(const Rect& outer, const Rect& inner) {
    return outer.contains(inner.min()) && outer.contains(inner.max());
}

} // namespace kuml::test
