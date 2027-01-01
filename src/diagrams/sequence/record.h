#pragma once

// Where everything was after the last tidying.
//
// normalize() sees only the current positions. Without the previous ones it
// could not tell a fragment that was dragged down from a message that was
// dragged up. The positions are kept inside the diagram, so that undo and files
// need nothing special: in the bends of one line without element and ends, which
// the canvas never shows.

#include "core/command/transaction.h"

#include <map>
#include <optional>

namespace kuml::sequence {

struct Placement {
    ViewId container; // the operand it lies in; empty: directly in the interaction
    ViewId previous;  // what came before it there
    Vec2 pos;         // messages: height of the line; x is that of the lifeline
    Vec2 size;        // messages: x is the lifeline, y the height of one to the same lifeline
                      // (0 in older files)
    Vec2 gap;         // lifelines: x is the top of the head, -1 if a message creates it. Others:
                      // the distance to what came before; y: the same for the end of a split message
    friend bool operator==(const Placement&, const Placement&) = default;
};
using Record = std::map<ViewId, Placement>;

bool isRecord(const EdgeView& edge);
std::optional<Record> readRecord(const Diagram& diagram);
void writeRecord(Transaction& tx, DiagramId diagram, const Record& record);

} // namespace kuml::sequence
