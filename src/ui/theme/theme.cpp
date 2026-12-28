#include "ui/theme/theme.h"

#include <imgui.h>

namespace kuml {

void applyTheme(const Settings& settings) {
    if (settings.theme == ThemeId::Dark)
        ImGui::StyleColorsDark();
    else
        ImGui::StyleColorsLight();
    // Windows outside the main window look like normal windows.
    ImGui::GetStyle().WindowRounding = 0.0f;
    ImGui::GetStyle().Colors[ImGuiCol_WindowBg].w = 1.0f;
}

DiagramColors diagramColors(const Settings& settings) {
    const bool dark = settings.theme == ThemeId::Dark;
    const auto grey = [](float v) { return Color{v, v, v, 1.0f}; };
    DiagramColors c;
    c.background = grey(dark ? 0.12f : 0.98f);
    c.grid = grey(dark ? 0.18f : 0.90f);
    c.nodeFill = grey(dark ? 0.20f : 1.0f);
    c.headerFill = grey(dark ? 0.26f : 0.93f);
    c.nodeBorder = c.edge = grey(dark ? 0.65f : 0.25f);
    c.text = grey(dark ? 0.92f : 0.10f);
    c.selection = dark ? settings.accentDark : settings.accentLight;
    c.error = {0.90f, 0.25f, 0.25f, 1.0f};
    return c;
}

} // namespace kuml
