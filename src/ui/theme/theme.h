#pragma once

#include "canvas/painter.h"
#include "ui/settings/settings.h"

namespace kuml {

// Applies the selected theme to ImGui. A plain version; task C adds the accent
// colour and the individual look of the two themes.
void applyTheme(const Settings& settings);
DiagramColors diagramColors(const Settings& settings);

} // namespace kuml
