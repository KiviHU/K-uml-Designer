#pragma once

#include "canvas/diagram_type.h"

namespace kuml::sequence {

// UML 2.5.1, clause 17.8. The time order lives in the model; tidy.h keeps the
// positions and the order in step.
//
// Nodes: lifelines, fragments with their operands inside, interaction uses,
// executions and destructions. Edges: messages, with the height of the line in
// EdgeView::bends (two points if it is received later than it is sent) and an
// empty end for lost and found ones.
class SequenceDiagramType : public DiagramType {
public:
    DiagramKind kind() const override { return DiagramKind::Sequence; }
    std::vector<Tool> tools() const override;

    // drawing.cpp
    NodeContent describe(const Project& project, const NodeView& node) const override;
    void drawNode(Painter& painter, const Project& project, const Diagram& diagram,
                  const NodeView& node) const override;
    EdgeAppearance edgeAppearance(const Project& project, const EdgeView& edge) const override;
    std::vector<EdgeLabel> edgeLabels(const Project& project, const EdgeView& edge) const override;
    std::optional<std::vector<Vec2>> fixedRoute(const Project& project, const Diagram& diagram,
                                                const EdgeView& edge) const override;

    // editing.cpp
    ViewId createNode(Transaction& tx, DiagramId diagram, const std::string& toolId, Vec2 position,
                      ViewId parent) const override;
    bool canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const override;
    ViewId createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const override;
    bool canReconnect(Project& project, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const override;
    bool reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const override;
    bool stretchEdge(const Project& project, Diagram& diagram, ViewId edge, EdgeSide side, Vec2 by,
                     ViewId over) const override;
    ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const override;
    void normalize(Transaction& tx, DiagramId diagram) const override;
    void viewsRenamed(Transaction& tx, DiagramId diagram, const std::map<ViewId, ViewId>& oldToNew) const override;

    // menu.cpp
    std::vector<MenuAction> menuActions(const Project& project, const Diagram& diagram, ViewId view) const override;
};

} // namespace kuml::sequence
