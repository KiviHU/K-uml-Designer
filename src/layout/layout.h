#pragma once

// Sizing and arranging nodes. Implemented by task E. The functions only
// compute; the caller applies the result in a Transaction.

#include "core/project.h"
#include "layout/node_content.h"

#include <functional>
#include <map>
#include <vector>

namespace kuml {

using DescribeNode = std::function<NodeContent(const NodeView&)>;
using NodeBounds = std::map<ViewId, Rect>; // only nodes that change

inline constexpr float kNodePadding = 8.0f;

inline constexpr float kContainerPadding = 16.0f; // between a container and its child nodes
inline constexpr float kActorFigureWidth = 40.0f;
inline constexpr float kActorFigureHeight = 60.0f; // the name starts below it
inline constexpr float kFolderTabHeight = 14.0f;   // the compartments start below the tab
inline constexpr float kNoteFold = 12.0f;          // folded corner, top right

// The smallest size at which every line fits without wrapping.
Vec2 fitSize(const NodeContent& content, const ITextMeasurer& measurer);

// The height a container needs for its own text, measured from its top edge.
// Child nodes belong below it.
float headerHeight(const NodeContent& content, const ITextMeasurer& measurer);

// Where the text goes inside a node. fitSize() assumes exactly this placement,
// so drawing with it guarantees that the text stays inside the shape.
struct TextPlacement {
    std::vector<std::vector<Rect>> lines; // [compartment][line], as in NodeContent
    std::vector<float> separators;        // y of the lines between compartments
};
TextPlacement placeText(const NodeContent& content, const Rect& bounds, const ITextMeasurer& measurer);

// In a left-to-right diagram containers have their header at the left instead,
// with the text turned: fitToContent() and arrange() see to that themselves.

// "Fit to content" for the given nodes; an empty list means all of them.
// Works from the inside out and grows enclosing containers. Child nodes never
// move and nodes keep their top left corner. The one exception is a container
// whose child covers its header or sticks out at the top or left: it grows in
// that direction.
NodeBounds fitToContent(const Diagram& diagram, const std::vector<ViewId>& nodes,
                        const DescribeNode& describe, const ITextMeasurer& measurer);

// Pushes overlapping nodes apart and moves as little as possible. Nodes that
// overlap nothing stay where they are, even if they are closer than `gap`.
// Child nodes follow their parent, and containers grow to keep them inside.
// Returns nothing for sequence diagrams, where fragments cover lifelines on purpose.
NodeBounds resolveOverlaps(const Diagram& diagram, float gap = 20.0f);

struct ArrangeResult {
    NodeBounds nodes;
    // Only edges whose bends change; an empty list means a line without bends.
    // The first and last bend are straight below, above or beside the end node,
    // not always at its centre: the line should meet the border at a right angle.
    std::map<ViewId, std::vector<Vec2>> bends;
};

// A diagram does not say what its lines and nodes mean, so pass the project
// whenever there is one. The other two are used together: they give the exact
// header height and minimum size of containers. Without them containers keep a
// default header and never shrink.
struct ArrangeOptions {
    const Project* project = nullptr;
    DescribeNode describe;
    const ITextMeasurer* measurer = nullptr;
};

// Layered arrangement for class, use case, state and activity diagrams; for a
// sequence diagram, lifelines side by side in model order. Node sizes do not
// change, except for containers. Arranging twice changes nothing. In a sequence
// diagram vertical positions follow from the time order and stay as they are;
// only the lifelines get a common top edge.
ArrangeResult arrange(const Diagram& diagram, const ArrangeOptions& options);
// Without a project. Lines of class and use case diagrams all count as
// generalizations, i.e. their target is placed above their source.
ArrangeResult arrange(const Diagram& diagram);

} // namespace kuml
