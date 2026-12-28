#include "ui/theme/widgets.h"

namespace kuml {

bool accentButton(const Settings& settings, const char* label, ImVec2 size) {
    const AccentShades accent = accentShades(settings);
    ImGui::PushStyleColor(ImGuiCol_Button, toImGui(accent.base));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, toImGui(accent.hover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, toImGui(accent.active));
    ImGui::PushStyleColor(ImGuiCol_Text, toImGui(accent.text));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

float comboWidth(const char* text) {
    return ImGui::CalcTextSize(text).x + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight();
}

} // namespace kuml
