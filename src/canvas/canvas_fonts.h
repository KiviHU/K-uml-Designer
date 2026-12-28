#pragma once

// The fonts of the drawing area. Like the ImGui context they belong to, they
// are global to the UI thread.

#include "layout/text_measurer.h"

#include <filesystem>

struct ImFont;

namespace kuml {

// Height of a text line in world units.
inline constexpr float kCanvasFontSize = 15.0f;

// An empty slot falls back to `regular`, and that to ImGui's default font.
struct CanvasFonts {
    ImFont* regular = nullptr;
    ImFont* bold = nullptr;
    ImFont* italic = nullptr;
    ImFont* boldItalic = nullptr;
};

void setCanvasFonts(const CanvasFonts& fonts);
ImFont* canvasFont(FontStyle style);

// Adds NotoSans-{Regular,Bold,Italic,BoldItalic}.ttf from the folder to the
// current ImGui context and uses them. Missing files leave their slot empty.
// Call it after adding the font of the user interface, which must be the first.
void loadCanvasFonts(const std::filesystem::path& folder);

// Measures as if the zoom were 100%, so results never depend on it. Needs a
// started ImGui frame.
class ImGuiTextMeasurer : public ITextMeasurer {
public:
    Vec2 measure(std::string_view text, FontStyle style) const override;
};

} // namespace kuml
