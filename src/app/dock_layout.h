#pragma once

#include <imgui.h>

namespace kuml {

// Rebuilds the default arrangement: tools and model on the left, the diagram in
// the middle, properties and problems below it.
void buildDefaultLayout(ImGuiID dockspace, ImVec2 size);

} // namespace kuml
