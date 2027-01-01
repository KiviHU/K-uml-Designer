#pragma once

#include "ui/app_context.h"

namespace kuml {

// Lets the user choose the diagrams of context.insertion, then inserts them.
// Draws nothing without one.
void drawInsertDialog(AppContext& context);

} // namespace kuml
