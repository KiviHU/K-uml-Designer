#pragma once

#include "ui/theme/theme.h"

#include <imgui.h>

namespace kuml {

inline ImVec4 toImGui(const Color& c) { return {c.r, c.g, c.b, c.a}; }

// A button filled with the accent colour: the default action, or an active tool.
bool accentButton(const Settings& settings, const char* label, ImVec2 size = {0, 0});

// Width of a combo box that shows `text` without cutting it off.
float comboWidth(const char* text);

} // namespace kuml
