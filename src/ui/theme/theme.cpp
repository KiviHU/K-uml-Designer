#include "ui/theme/theme.h"

#include "canvas/canvas_fonts.h"

#include <imgui.h>

#include <stdexcept>
#include <string>

namespace kuml {

namespace {

constexpr float kFontSize = 17.0f;

struct Palette {
    Color window, popup, bar, frame, button, border, text, dim;
};

constexpr Color rgb(unsigned hex) {
    return {static_cast<float>(hex >> 16U & 0xFFU) / 255.0f, static_cast<float>(hex >> 8U & 0xFFU) / 255.0f,
            static_cast<float>(hex & 0xFFU) / 255.0f, 1.0f};
}

// Dark: cool blue-greys. Light: warm paper tones.
constexpr Palette kDark{rgb(0x1e2127), rgb(0x262a32), rgb(0x15171c), rgb(0x2b303a),
                        rgb(0x343a46), rgb(0x3b424f), rgb(0xe3e6eb), rgb(0x98a0ae)};
constexpr Palette kLight{rgb(0xfaf9f6), rgb(0xffffff), rgb(0xe9e6df), rgb(0xffffff),
                         rgb(0xefece6), rgb(0xc9c4b9), rgb(0x23211d), rgb(0x6b675f)};

const Palette& palette(ThemeId theme) { return theme == ThemeId::Dark ? kDark : kLight; }

// Dark is compact and angular with flat surfaces.
void darkShape(ImGuiStyle& s) {
    s.WindowPadding = {8, 8};
    s.FramePadding = {8, 4};
    s.CellPadding = {6, 3};
    s.ItemSpacing = {8, 5};
    s.ItemInnerSpacing = {6, 4};
    s.IndentSpacing = 18;
    s.ScrollbarSize = 13;
    s.GrabMinSize = 10;
    s.WindowBorderSize = s.PopupBorderSize = s.ChildBorderSize = 1;
    s.FrameBorderSize = 0;
    s.ChildRounding = s.FrameRounding = s.PopupRounding = s.GrabRounding = s.TabRounding = 2;
    s.ScrollbarRounding = 2;
    s.TabBorderSize = 0;
    s.TabBarOverlineSize = 2;
}

// Light is airy, with round, outlined controls.
void lightShape(ImGuiStyle& s) {
    s.WindowPadding = {12, 12};
    s.FramePadding = {11, 6};
    s.CellPadding = {8, 5};
    s.ItemSpacing = {10, 8};
    s.ItemInnerSpacing = {8, 6};
    s.IndentSpacing = 22;
    s.ScrollbarSize = 15;
    s.GrabMinSize = 14;
    s.WindowBorderSize = s.PopupBorderSize = s.ChildBorderSize = 1;
    s.FrameBorderSize = 1;
    s.ChildRounding = s.FrameRounding = s.PopupRounding = s.GrabRounding = s.TabRounding = 8;
    s.ScrollbarRounding = 8;
    s.TabBorderSize = 1;
    s.TabBarOverlineSize = 0;
}

ImVec4 vec(const Color& c, float alpha = 1.0f) { return {c.r, c.g, c.b, alpha}; }

} // namespace

AccentShades accentShades(const Settings& settings) {
    const Palette& p = palette(settings.theme);
    return accentShades(settings.accent(), p.window, p.text);
}

void applyTheme(const Settings& settings) {
    const bool dark = settings.theme == ThemeId::Dark;
    const Palette& p = palette(settings.theme);
    const AccentShades accent = accentShades(settings);

    ImGuiStyle& style = ImGui::GetStyle();
    // Both functions set the same fields, so nothing of the other theme remains.
    if (dark)
        darkShape(style);
    else
        lightShape(style);
    // Windows outside the main window look like normal windows.
    style.WindowRounding = 0;
    style.SeparatorTextBorderSize = 1;
    style.WindowMenuButtonPosition = ImGuiDir_None;

    if (dark)
        ImGui::StyleColorsDark();
    else
        ImGui::StyleColorsLight();
    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = vec(p.text);
    c[ImGuiCol_TextDisabled] = vec(p.dim);
    c[ImGuiCol_WindowBg] = vec(p.window);
    c[ImGuiCol_ChildBg] = vec(p.window, 0);
    c[ImGuiCol_PopupBg] = vec(p.popup);
    c[ImGuiCol_Border] = vec(p.border);
    c[ImGuiCol_FrameBg] = vec(p.frame);
    c[ImGuiCol_FrameBgHovered] = vec(accent.selectionHover);
    c[ImGuiCol_FrameBgActive] = vec(accent.selection);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = c[ImGuiCol_TitleBgActive] = vec(p.bar);
    c[ImGuiCol_MenuBarBg] = vec(p.bar);
    c[ImGuiCol_DockingEmptyBg] = vec(p.bar);
    c[ImGuiCol_ScrollbarBg] = vec(p.window, 0);
    c[ImGuiCol_ScrollbarGrab] = vec(p.border);
    c[ImGuiCol_ScrollbarGrabHovered] = vec(p.dim);
    c[ImGuiCol_ScrollbarGrabActive] = vec(accent.line);
    c[ImGuiCol_CheckMark] = vec(ensureContrast(accent.base, p.frame, 3.0f));
    c[ImGuiCol_CheckboxSelectedBg] = vec(p.frame);
    c[ImGuiCol_SliderGrab] = vec(accent.line);
    c[ImGuiCol_SliderGrabActive] = vec(accent.active);
    c[ImGuiCol_Button] = vec(p.button);
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = vec(accent.selectionHover);
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = vec(accent.selectionActive);
    c[ImGuiCol_Header] = vec(accent.selection);
    c[ImGuiCol_Separator] = vec(p.border);
    c[ImGuiCol_SeparatorHovered] = c[ImGuiCol_ResizeGripHovered] = vec(accent.line, 0.7f);
    c[ImGuiCol_SeparatorActive] = c[ImGuiCol_ResizeGripActive] = vec(accent.line);
    c[ImGuiCol_ResizeGrip] = vec(p.border, 0.5f);
    c[ImGuiCol_InputTextCursor] = vec(p.text);
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = vec(p.bar);
    c[ImGuiCol_TabHovered] = vec(accent.selectionHover);
    c[ImGuiCol_TabSelected] = vec(dark ? p.window : accent.selection);
    c[ImGuiCol_TabDimmedSelected] = vec(p.window);
    c[ImGuiCol_TabSelectedOverline] = vec(accent.line);
    c[ImGuiCol_TabDimmedSelectedOverline] = vec(p.border);
    c[ImGuiCol_DockingPreview] = vec(accent.line, 0.45f);
    c[ImGuiCol_TableHeaderBg] = vec(p.bar);
    c[ImGuiCol_TableBorderStrong] = vec(p.border);
    c[ImGuiCol_TableBorderLight] = vec(mix(p.window, p.border, 0.6f));
    c[ImGuiCol_TableRowBg] = vec(p.window, 0);
    c[ImGuiCol_TableRowBgAlt] = vec(p.text, 0.03f);
    c[ImGuiCol_TextLink] = vec(ensureContrast(accent.base, p.window, 4.5f));
    c[ImGuiCol_TextSelectedBg] = vec(accent.selectionActive);
    c[ImGuiCol_TreeLines] = vec(p.border);
    c[ImGuiCol_DragDropTarget] = c[ImGuiCol_NavCursor] = c[ImGuiCol_UnsavedMarker] = vec(accent.line);
    c[ImGuiCol_DragDropTargetBg] = vec(accent.line, 0.15f);
    c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, dark ? 0.5f : 0.3f};
}

DiagramColors diagramColors(const Settings& settings) {
    const bool dark = settings.theme == ThemeId::Dark;
    DiagramColors c;
    c.background = dark ? rgb(0x17191e) : rgb(0xffffff);
    c.grid = dark ? rgb(0x3a404b) : rgb(0xebe8e1); // dots need more contrast than lines
    c.nodeFill = dark ? rgb(0x262b34) : rgb(0xfffdf5);
    c.headerFill = dark ? rgb(0x323946) : rgb(0xf3eedd);
    c.nodeBorder = dark ? rgb(0x8b95a7) : rgb(0x5c564a);
    c.edge = dark ? rgb(0xaab3c2) : rgb(0x3d392f);
    c.text = dark ? kDark.text : kLight.text;
    c.selection = ensureContrast(settings.accent(), c.background, 3.0f);
    c.error = severityColor(settings.theme, Severity::Error);
    return c;
}

Color severityColor(ThemeId theme, Severity severity) {
    const bool dark = theme == ThemeId::Dark;
    switch (severity) {
    case Severity::Error: return dark ? rgb(0xff7b72) : rgb(0xb42318);
    case Severity::Warning: return dark ? rgb(0xf0b849) : rgb(0x8a5300);
    case Severity::Info: return dark ? rgb(0x79b8ff) : rgb(0x1d5fa8);
    case Severity::Off: break;
    }
    return palette(theme).dim;
}

GridLook gridLook(ThemeId theme) {
    return theme == ThemeId::Dark ? GridLook{GridStyle::Dots, 20.0f} : GridLook{GridStyle::Lines, 20.0f};
}

void loadFonts(const std::filesystem::path& directory) {
    ImFontAtlas& atlas = *ImGui::GetIO().Fonts;
    for (const char* name : {"NotoSans-Regular.ttf", "NotoSans-Bold.ttf", "NotoSans-Italic.ttf",
                             "NotoSans-BoldItalic.ttf"}) {
        // u8string: ImGui expects UTF-8 file names, also on Windows.
        const std::u8string file = (directory / name).u8string();
        if (!atlas.AddFontFromFileTTF(reinterpret_cast<const char*>(file.c_str()), kFontSize))
            throw std::runtime_error(std::string("Cannot load the font ") + name);
    }
    setCanvasFonts({fontFor(FontStyle::Regular), fontFor(FontStyle::Bold), fontFor(FontStyle::Italic),
                    fontFor(FontStyle::BoldItalic)});
}

ImFont* fontFor(FontStyle style) {
    const ImVector<ImFont*>& fonts = ImGui::GetIO().Fonts->Fonts;
    const int index = static_cast<int>(style);
    return index < fonts.Size ? fonts[index] : nullptr;
}

} // namespace kuml
