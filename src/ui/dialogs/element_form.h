#pragma once

// Which fields each kind of element has. The panel and the popup draw the same
// ones; only where the changes go is different.

#include "ui/dialogs/form.h"

namespace kuml {

// Draws nothing if the element does not exist.
void drawElementForm(Form& form, ElementId element);
void drawDiagramForm(Form& form, DiagramId diagram);

} // namespace kuml
