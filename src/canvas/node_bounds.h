#pragma once

// Changing the bounds of nodes together with the lines attached to them. All
// functions work on an open Transaction and return false if nothing changed.

#include "canvas/diagram_type.h"
#include "layout/layout.h"
#include "layout/text_measurer.h"

#include <vector>

namespace kuml {

// Sets the bounds; the lines stay attached.
bool setNodeBounds(Transaction& tx, DiagramId diagram, const DiagramType& type, const NodeBounds& bounds);

// "Fit to content" for the given nodes; an empty list means all of them. From
// then on they follow their text again (NodeView::autoSize).
bool fitNodes(Transaction& tx, DiagramId diagram, const DiagramType& type, const ITextMeasurer& measurer,
              const std::vector<ViewId>& nodes);

// Adapts the nodes with autoSize to their text. Call it before the commit of
// everything that may change a text. The second form does so on all diagrams.
// Nodes shrink only if this transaction touched their element or something in
// it; all others, and containers, only grow. So an edit has no effect on
// distant nodes that still have enough room.
bool refitNodes(Transaction& tx, DiagramId diagram, const DiagramType& type, const ITextMeasurer& measurer);
bool refitNodes(Transaction& tx, const DiagramTypeRegistry& types, const ITextMeasurer& measurer);

// For changes made outside the canvas (deleting, properties, quick fixes): call
// it once before the commit. Refits all diagrams, then tidies those the change
// concerns with DiagramType::normalize(). The others stay as they are.
void updateDiagrams(Transaction& tx, const DiagramTypeRegistry& types, const ITextMeasurer& measurer);

// Places nodes and lines anew.
bool arrangeNodes(Transaction& tx, DiagramId diagram, const DiagramType& type, const ITextMeasurer& measurer);

} // namespace kuml
