#pragma once

#include "canvas/diagram_type.h"

namespace kuml {

// Use case diagrams: clause 18 of the UML specification.
//
// The system boundary is the node of a classifier, the subject. A use case is
// drawn inside of it (NodeView::parent) only if the classifier is one of its
// subjects; the package that owns the use case does not matter (18.1.4). Actors
// and other boundaries are never inside.
//
// An extend starts at the extending use case, an include at the including one.
// Associations, dependencies and comments look as on a class diagram.
class UseCaseDiagramType : public DiagramType {
public:
    DiagramKind kind() const override { return DiagramKind::UseCase; }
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
    bool canReconnect(Project& project, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const override;
    bool reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const override;
    // Into a boundary: the use case gets the subject. Out of it: it loses it. An
    // actor dropped on a boundary is put beside it.
    bool reparent(Transaction& tx, DiagramId diagram, ViewId node, ViewId parent) const override;
    ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const override;
    std::vector<MenuAction> menuActions(const Project& project, const Diagram& diagram, ViewId view) const override;
    // Follows changes made elsewhere: a use case that lost its subject leaves the
    // boundary, and lines end where their relationship does.
    void normalize(Transaction& tx, DiagramId diagram) const override;
};

} // namespace kuml
