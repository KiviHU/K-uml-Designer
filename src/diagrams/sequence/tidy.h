#pragma once

// Keeps the model order and the positions of a sequence diagram consistent.

#include "core/command/transaction.h"

#include <string>

namespace kuml::sequence {

enum class TidyMode {
    // What the user moved goes to its new place in the time order. Views
    // without a position (an edge without bends, a node without a size) are put
    // where the model says.
    Positions,
    // The model decides everything, as close together as possible.
    Model,
};

// Changes the model order, the ownership of events, the covered lifelines and
// all positions. Then adapts the other diagrams of the same interaction. Doing
// it twice changes nothing. Returns false if the diagram shows no interaction.
bool tidy(Transaction& tx, DiagramId diagram, TidyMode mode = TidyMode::Positions);

// A cautious guess, as there is no text measurer here.
float textWidth(const std::string& text);

} // namespace kuml::sequence
