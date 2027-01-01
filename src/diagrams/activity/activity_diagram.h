#pragma once

#include "canvas/diagram_type.h"

namespace kuml {

// UML activity diagrams (clauses 15 and 16). The context of the diagram is the
// Activity. See diagrams/activity/lanes.h for partitions.
class ActivityDiagramType : public DiagramType {
public:
    DiagramKind kind() const override { return DiagramKind::Activity; }
    std::vector<Tool> tools() const override;

    NodeContent describe(const Project& project, const NodeView& node) const override;
    void drawNode(Painter& painter, const Project& project, const Diagram& diagram,
                  const NodeView& node) const override;
    EdgeAppearance edgeAppearance(const Project& project, const EdgeView& edge) const override;
    std::vector<EdgeLabel> edgeLabels(const Project& project, const EdgeView& edge) const override;

    ViewId createNode(Transaction& tx, DiagramId diagram, const std::string& toolId, Vec2 position,
                      ViewId parent) const override;
    // The tool for control flows draws an object flow where only that is possible.
    bool canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const override;
    ViewId createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const override;
    bool reparent(Transaction& tx, DiagramId diagram, ViewId node, ViewId parent) const override;
    Companions dragCompanions(const Project& project, const Diagram& start, const std::set<ViewId>& nodes,
                              Vec2& shift) const override;
    // Nodes, partitions and flows of this activity, and its parameters. An
    // operation becomes a call, an actor a partition, any other type an object
    // node. On the header of a partition, a class or actor becomes what it represents.
    ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const override;
    std::vector<MenuAction> menuActions(const Project& project, const Diagram& diagram, ViewId view) const override;
    void normalize(Transaction& tx, DiagramId diagram) const override;

private:
    Vec2 initialSize(const Project& project, const Diagram& diagram, const NodeView& node) const;
    ViewId addNode(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position, ViewId lane) const;
    ViewId showNode(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const;
    ViewId showPartition(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const;
};

} // namespace kuml
