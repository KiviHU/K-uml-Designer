#pragma once

#include "canvas/diagram_type.h"

namespace kuml {

// UML state machine diagrams (clause 14.2.4). The context of the diagram is the
// StateMachine. See region_views.h for the way regions are stored.
class StateDiagramType : public DiagramType {
public:
    DiagramKind kind() const override { return DiagramKind::StateMachine; }
    std::vector<Tool> tools() const override;

    NodeContent describe(const Project& project, const NodeView& node) const override;
    void drawNode(Painter& painter, const Project& project, const Diagram& diagram,
                  const NodeView& node) const override;
    EdgeAppearance edgeAppearance(const Project& project, const EdgeView& edge) const override;
    std::vector<EdgeLabel> edgeLabels(const Project& project, const EdgeView& edge) const override;

    ViewId createNode(Transaction& tx, DiagramId diagram, const std::string& toolId, Vec2 position,
                      ViewId parent) const override;
    bool canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const override;
    ViewId createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const override;
    bool reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const override;
    bool reparent(Transaction& tx, DiagramId diagram, ViewId node, ViewId parent) const override;
    // States and pseudostates of this machine with their transitions, single
    // transitions, and other state machines, which become a submachine state.
    ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const override;
    std::vector<MenuAction> menuActions(const Project& project, const Diagram& diagram, ViewId view) const override;
    void normalize(Transaction& tx, DiagramId diagram) const override;

private:
    std::vector<MenuAction> transitionActions(const Project& project, const Diagram& diagram,
                                              const EdgeView& edge) const;
    ViewId showVertex(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const;
};

} // namespace kuml
