#pragma once

// The view: where and how model elements appear on a diagram. One element may
// have any number of views; deleting a view never deletes the element.

#include "core/geometry.h"
#include "core/ids.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace kuml {

enum class DiagramKind : std::uint8_t { Class, UseCase, StateMachine, Activity, Sequence };
enum class RouteStyle : std::uint8_t { Orthogonal, Free };

enum class LabelRole : std::uint8_t {
    Name, // also the full transition or message text without the guard
    Guard,
    SourceMultiplicity, TargetMultiplicity,
    SourceRole, TargetRole,
    Stereotype, // «include», «extend», ...
    Weight,
};

// A label is placed at a point on the line plus a free offset, so that it can
// be dragged anywhere and still follows the line.
struct LabelView {
    LabelRole role = LabelRole::Name;
    float anchorT = 0.5f; // position along the line length, 0 = source, 1 = target
    Vec2 offset;          // from the anchor to the label centre
    friend bool operator==(const LabelView&, const LabelView&) = default;
};

struct NodeView {
    ViewId id;
    ElementId element;
    ViewId parent; // enclosing node (composite state, partition, subject), if any
    Rect bounds;   // always absolute, also for nested nodes
    bool autoSize = true;
    friend bool operator==(const NodeView&, const NodeView&) = default;
};

struct EdgeView {
    ViewId id;
    ElementId element;
    ViewId source;
    ViewId target;
    RouteStyle style = RouteStyle::Orthogonal;
    std::vector<Vec2> bends; // corners between the two ends, absolute
    std::vector<LabelView> labels; // only roles moved by the user; others use defaults
    friend bool operator==(const EdgeView&, const EdgeView&) = default;
};

struct Diagram {
    DiagramId id;
    DiagramKind kind = DiagramKind::Class;
    std::string name;
    // The StateMachine, Activity or Interaction it shows; a Package for class
    // and use case diagrams. New elements are created in it.
    ElementId context;
    // Activity diagrams only: the flow runs from left to right, and partitions lie
    // below each other with their name at the left.
    bool leftToRight = false;
    std::map<ViewId, NodeView> nodes;
    std::map<ViewId, EdgeView> edges;
    friend bool operator==(const Diagram&, const Diagram&) = default;
};

} // namespace kuml
