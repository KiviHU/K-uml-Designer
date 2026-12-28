#pragma once

#include "canvas/painter.h"
#include "ui/settings/settings.h"
#include "ui/theme/accent.h"

#include <cstdint>
#include <filesystem>

struct ImFont;

namespace kuml {

// Applies the selected theme, its accent colour and its shapes to ImGui.
void applyTheme(const Settings& settings);

DiagramColors diagramColors(const Settings& settings);
AccentShades accentShades(const Settings& settings);
// Readable on the background of a panel.
Color severityColor(ThemeId theme, Severity severity);

// The themes also differ in how the grid is drawn, not only in its colour.
enum class GridStyle : std::uint8_t { Dots, Lines };
struct GridLook {
    GridStyle style = GridStyle::Dots;
    float spacing = 20.0f; // world units
};
GridLook gridLook(ThemeId theme);

// Loads the four styles in the order of FontStyle, so that
// io.Fonts->Fonts[int(style)] is the font of a style. Throws std::runtime_error.
void loadFonts(const std::filesystem::path& directory);
// Null if the fonts are not loaded; PushFont() then keeps the current one.
ImFont* fontFor(FontStyle style);

} // namespace kuml
