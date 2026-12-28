#pragma once

// Moving one end of an existing line to another node, in the view and in the
// model.

#include "canvas/diagram_type.h"

namespace kuml {

// The defaults of DiagramType::canReconnect() and reconnect().

// Whether the diagram type would allow a line of the same kind between the new
// ends. DiagramType knows tools but not which tool made a line, so this tries
// them out: in a transaction that is always rolled back, it removes the line
// and looks for a tool that creates the same kind of element. The project is
// unchanged afterwards, except that a few ids are used up.
bool canReconnect(Project& project, const DiagramType& type, DiagramId diagram, ViewId edge, EdgeSide side,
                  ViewId node);

// Points the view and its element to the new node. Returns false, and changes
// nothing, if the element has no end that could be moved.
bool reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node);

} // namespace kuml
