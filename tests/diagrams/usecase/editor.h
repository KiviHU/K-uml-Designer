#pragma once

#include "../../core/builder.h"
#include "../recording_painter.h"
#include "canvas/node_bounds.h"
#include "canvas/scene.h"
#include "core/command/model_edits.h"
#include "diagrams/usecase/usecase_diagram.h"
#include "i18n/translator.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace kuml::test {

// A use case diagram of the root package, edited the way the canvas does it.
struct UseCaseEditor : Builder {
    UseCaseDiagramType type;
    FixedTextMeasurer measurer;
    DiagramId diagram;

    UseCaseEditor() {
        translator().load(std::filesystem::path(KUML_ASSETS_DIR) / "lang");
        translator().setLanguage("en");
        diagram = newDiagram();
    }
    DiagramId newDiagram() {
        return change([&](Transaction& tx) { return tx.createDiagram(DiagramKind::UseCase, root(), "Main").id; });
    }

    const Diagram& views() const { return project.get(diagram); }
    const NodeView& node(ViewId id) const { return views().nodes.at(id); }
    const EdgeView& edge(ViewId id) const { return views().edges.at(id); }
    const Element& elementOf(ViewId id) const {
        const auto it = views().nodes.find(id);
        return project.get(it != views().nodes.end() ? it->second.element : edge(id).element);
    }
    const std::vector<ElementId>& subjects(ViewId id) const { return elementOf(id).as<UseCaseData>().subjects; }
    const ExtendData& extendOf(ViewId id) const { return elementOf(id).as<ExtendData>(); }

    ElementId actor(std::string name) { return add(ElementKind::Actor, root(), std::move(name)); }
    ElementId useCase(std::string name) { return add(ElementKind::UseCase, root(), std::move(name)); }
    ElementId point(ElementId owner, std::string name) {
        return add(ElementKind::ExtensionPoint, owner, std::move(name));
    }

    // As every change on the canvas: refit where it does, then normalize.
    template <class F> auto edit(F&& f, bool refit = true) {
        return change([&](Transaction& tx) {
            const auto result = f(tx);
            if (refit)
                refitNodes(tx, diagram, type, measurer);
            type.normalize(tx, diagram);
            return result;
        });
    }
    ViewId containerAt(Vec2 at) const {
        ViewId result;
        for (const SceneNode& n : buildScene(project, views(), type, measurer).nodes)
            if (n.isContainer && n.outline.bounds.contains(at))
                result = n.id;
        return result;
    }
    ViewId create(const std::string& tool, Vec2 at) {
        return edit([&](Transaction& tx) { return type.createNode(tx, diagram, tool, at, containerAt(at)); });
    }
    // A bare node, without anything the diagram type would do.
    ViewId show(ElementId element, Vec2 at = {}) {
        return change([&](Transaction& tx) { return tx.addNode(diagram, element, {at, {140, 60}}).id; });
    }
    ViewId drop(ElementId element, Vec2 at = {}) {
        return edit([&](Transaction& tx) { return type.dropElement(tx, diagram, element, at); });
    }
    bool can(const std::string& tool, ViewId source, ViewId target) const {
        return type.canConnect(project, views(), {tool, source, target, {}, {}});
    }
    ViewId connect(const std::string& tool, ViewId source, ViewId target) {
        REQUIRE(can(tool, source, target));
        const ViewId created =
            edit([&](Transaction& tx) { return type.createEdge(tx, diagram, {tool, source, target, {}, {}}); }, false);
        REQUIRE(created);
        return created;
    }
    bool canMove(ViewId line, EdgeSide side, ViewId to) {
        const Project before = project;
        const bool result = type.canReconnect(project, diagram, line, side, to);
        CHECK(project == before);
        return result;
    }
    bool move(ViewId line, EdgeSide side, ViewId to) {
        return edit([&](Transaction& tx) { return type.reconnect(tx, diagram, line, side, to); }, false);
    }
    // Drops a node with its corner at `to`; the mouse is at its centre.
    bool dragTo(ViewId id, Vec2 to) {
        return edit([&](Transaction& tx) {
            const Vec2 shift = to - node(id).bounds.pos;
            for (auto& [other, view] : tx.edit(diagram).nodes)
                if (other == id || view.parent == id)
                    view.bounds.pos = view.bounds.pos + shift;
            const ViewId parent = containerAt(node(id).bounds.center());
            return parent != node(id).parent && parent != id && type.reparent(tx, diagram, id, parent);
        }, false);
    }
    MenuAction menu(ViewId id, const std::string& name) const {
        for (MenuAction& action : type.menuActions(project, views(), id))
            if (action.labelKey == "diagram_usecase.menu." + name || action.labelKey == name)
                return std::move(action);
        return {{}, nullptr, false};
    }
    bool choose(ViewId id, const std::string& name) {
        const MenuAction action = menu(id, name);
        REQUIRE(action.enabled);
        return edit([&](Transaction& tx) { return action.apply(tx); });
    }
    std::string label(ViewId line, LabelRole role) const {
        for (const EdgeLabel& l : type.edgeLabels(project, edge(line)))
            if (l.role == role)
                return l.text;
        return {};
    }
    RecordingPainter draw(ViewId id) const {
        RecordingPainter painter;
        type.drawNode(painter, project, views(), node(id));
        return painter;
    }
};

inline bool encloses(const Rect& outer, const Rect& inner) {
    return outer.contains(inner.min()) && outer.contains(inner.max());
}

} // namespace kuml::test
