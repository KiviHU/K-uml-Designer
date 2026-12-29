#pragma once

#include "canvas/diagram_type.h"

namespace kuml {

// Class diagrams: clauses 9 to 12 of the UML specification.
//
// The source of an aggregation or composition is the whole: the diamond is where
// the drag starts. In the model the kind of aggregation is stored at the part,
// memberEnds[1], as 11.5.4 puts the diamond opposite the end marked with it.
//
// The dashed line of a comment has an empty EdgeView::element. Its source is
// always the comment, its target shows one of the annotatedElements.
class ClassDiagramType : public DiagramType {
public:
    DiagramKind kind() const override { return DiagramKind::Class; }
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
    bool reparent(Transaction& tx, DiagramId diagram, ViewId node, ViewId parent) const override;
    ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const override;
    std::vector<MenuAction> menuActions(const Project& project, const Diagram& diagram, ViewId view) const override;
    // Removes comment lines to elements that are no longer annotated.
    void normalize(Transaction& tx, DiagramId diagram) const override;
    void setRelaxedRules(const std::set<std::string>& ids) override { severalSuperclasses_ = ids.contains("CLS-01"); }

private:
    bool severalSuperclasses_ = false;
};

} // namespace kuml
