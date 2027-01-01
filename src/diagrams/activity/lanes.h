#pragma once

// Partitions as swimlanes (15.6.4.1): vertical lanes with their name on top, or
// in a left-to-right diagram horizontal ones with their name at the left. What is
// said here about the first kind holds for the second one with x and y swapped.
//
// Which partition a node belongs to is stored in the model, in
// PartitionData::nodes; subpartitions are children of their partition.
// NodeView::parent only follows it: the view of the partition, or of the nearest
// partition around it that is shown.
//
// The lanes of one level (all without a parent, or all in the same partition)
// form a block: they touch each other, have the same top and height, and their
// order follows from their positions. As soon as a partition has subpartitions,
// nodes are drawn in one of those.

#include "canvas/diagram_type.h"

#include <optional>

namespace kuml::activity {

ViewId findView(const Diagram& diagram, ElementId element); // the first one, or empty

// Brings NodeView::parent in line with the model. A node that lies in a lane but
// belongs to no partition (because its own was deleted) joins that of the lane.
void syncViews(Transaction& tx, DiagramId diagram, const DiagramType& type);
// Arranges the lanes as described above; their contents move along. A lane that
// was just resized (its autoSize is off) decides about the height of the block.
void tidyLanes(Transaction& tx, DiagramId diagram, const DiagramType& type);

// The innermost lane for something at `position`: starts at `container` or the
// nearest lane around it and goes down into the closest subpartition.
ViewId laneAt(const Project& project, const Diagram& diagram, ViewId container, Vec2 position);
// The lane whose header is at this position, or empty.
ViewId laneHeaderAt(const Project& project, const Diagram& diagram, const DiagramType& type, Vec2 position);

// Enlarges the lanes around a node until it lies inside, just like "Fit to content".
void encloseNode(Transaction& tx, DiagramId diagram, const DiagramType& type, ViewId node);

struct NewLane {
    ViewId outer; // the partition around it, or empty
    ViewId after; // directly behind this lane; empty: beside the block, on the side of `position`
    std::optional<Vec2> position;
};
// A view for a partition whose owner is already right.
ViewId addLane(Transaction& tx, DiagramId diagram, const DiagramType& type, ElementId partition, const NewLane& place);
// A new partition. The first one in a partition takes over the nodes of it; one
// that has no partition around it takes over the free nodes below it.
ViewId createLane(Transaction& tx, DiagramId diagram, const DiagramType& type, const NewLane& place);
// Changes between the two directions. The nodes keep their places relative to each
// other, and their sizes; only the bars of forks and joins turn. Lines are routed
// anew.
void turnDiagram(Transaction& tx, DiagramId diagram, const DiagramType& type);
// A lane that is dragged up or down takes the whole block along; sideways it only
// changes its place in it. A small step up or down on the way sideways is dropped.
DiagramType::Companions laneCompanions(const Project& project, const Diagram& start, const std::set<ViewId>& nodes,
                                       Vec2& shift);
// Moves a partition with all its contents. False if it cannot go there.
bool moveLane(Transaction& tx, DiagramId diagram, const DiagramType& type, ViewId lane, ViewId outer);

// Moves a node to the partition of this lane, or out of all, on all diagrams of
// the activity.
void moveToLane(Transaction& tx, DiagramId diagram, const DiagramType& type, ViewId node, ViewId lane);

} // namespace kuml::activity
