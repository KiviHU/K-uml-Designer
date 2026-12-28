#include "canvas/canvas_fonts.h"

#include <imgui.h>

#include <cfloat>
#include <string>

namespace kuml {

namespace {
CanvasFonts current;
} // namespace

void setCanvasFonts(const CanvasFonts& fonts) { current = fonts; }

ImFont* canvasFont(FontStyle style) {
    ImFont* font = nullptr;
    switch (style) {
    case FontStyle::Regular: break;
    case FontStyle::Bold: font = current.bold; break;
    case FontStyle::Italic: font = current.italic; break;
    case FontStyle::BoldItalic: font = current.boldItalic; break;
    }
    if (!font)
        font = current.regular;
    if (!font) {
        // Not ImGui::GetFont(): the result must not depend on PushFont().
        const ImGuiIO& io = ImGui::GetIO();
        font = io.FontDefault ? io.FontDefault : io.Fonts->Fonts[0];
    }
    return font;
}

void loadCanvasFonts(const std::filesystem::path& folder) {
    const auto load = [&](const char* style) -> ImFont* {
        const std::filesystem::path file = folder / (std::string("NotoSans-") + style + ".ttf");
        std::error_code error;
        if (!std::filesystem::exists(file, error))
            return nullptr;
        const std::u8string name = file.u8string(); // ImGui expects UTF-8 on every platform
        return ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(name.c_str()),
                                                        kCanvasFontSize);
    };
    setCanvasFonts({load("Regular"), load("Bold"), load("Italic"), load("BoldItalic")});
}

Vec2 ImGuiTextMeasurer::measure(std::string_view text, FontStyle style) const {
    if (text.empty())
        return {0.0f, kCanvasFontSize};
    const ImVec2 size = canvasFont(style)->CalcTextSizeA(kCanvasFontSize, FLT_MAX, 0.0f, text.data(),
                                                         text.data() + text.size());
    return {size.x, size.y};
}

} // namespace kuml
