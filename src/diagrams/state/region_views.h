#pragma once

// How regions appear on a diagram.
//
// The view model knows only NodeView, so the area of a region is a NodeView too,
// whose element is the Region:
//  - A state (or state machine) with one region has no view for it. The contents
//    are direct child views of the state. This is the usual composite state, and
//    also what a file without region views contains.
//  - With two or more regions, each has a view. It is a child of the view of the
//    state, or has no parent for the regions of the state machine itself, and
//    contains the views of its contents. Regions never overlap; the dashed line
//    is drawn between neighbours. Whether they lie below or beside each other,
//    and in which order, follows from their positions alone.
//
// So canvas and layout treat regions like any other container: the innermost
// container under the mouse is the region an element is drawn in, "Fit to
// content" sizes it, and moving a state takes its regions along.

#include "canvas/diagram_type.h"

#include <vector>

namespace kuml::state {

inline constexpr float kRegionGap = 16.0f; // with the dashed line in the middle

ViewId findView(const Diagram& diagram, ElementId element); // the first one, or empty

struct RegionOrder {
    bool beside = false;              // separated by vertical lines
    std::vector<std::size_t> indices; // from the top or the left
};
RegionOrder orderRegions(const std::vector<Rect>& regions);

// Brings the views in line with the model: region views as described above, the
// parent of every view, and no line for an internal transition.
void syncViews(Transaction& tx, DiagramId diagram, const DiagramType& type);

// Moves overlapping regions apart with everything in them and enlarges the
// states around them. Does nothing if they have enough room.
void separateRegions(Transaction& tx, DiagramId diagram, const DiagramType& type);

// Enlarges the containers around a node until it lies inside, just like "Fit to
// content" does.
void encloseNode(Transaction& tx, DiagramId diagram, const DiagramType& type, ViewId node);

// Adds a region, so that the owner (a state or state machine) has at least two.
// Returns the new one.
ElementId addRegion(Transaction& tx, DiagramId diagram, const DiagramType& type, ElementId owner);
// Regions without contents that may go: a state machine keeps one (14.5.10), and
// so does a state with entry or exit points (14.5.9.8).
std::vector<ElementId> removableRegions(const Project& project, ElementId owner);

// Where an element belongs that is placed at a position of the diagram.
struct Place {
    ElementId owner; // Region; for entry and exit points the State or StateMachine
    ViewId view;     // the container on the diagram, empty for the diagram itself
};
// `container` is the innermost container below the position. A simple state
// becomes a composite one. The owner is empty if the diagram has no state machine.
Place placeAt(Transaction& tx, DiagramId diagram, ViewId container, Vec2 position, bool connectionPoint);

} // namespace kuml::state
