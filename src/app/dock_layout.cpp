#include "app/dock_layout.h"

#include "ui/panels/panel.h"

#include <imgui_internal.h> // DockBuilder is not part of the public API yet

namespace kuml {

void buildDefaultLayout(ImGuiID dockspace, ImVec2 size) {
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, size);

    ImGuiID center = dockspace;
    ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.25f, nullptr, &center);
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);
    const ImGuiID explorer = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.65f, nullptr, &left);
    ImGuiID explorerTop = explorer;
    const ImGuiID minimap = ImGui::DockBuilderSplitNode(explorerTop, ImGuiDir_Down, 0.28f, nullptr, &explorerTop);

    const auto dock = [](const char* panel, ImGuiID node) {
        ImGui::DockBuilderDockWindow(windowName(panel).c_str(), node);
    };
    dock("toolbox", left);
    dock("explorer", explorerTop);
    dock("minimap", minimap);
    dock("diagram", center);
    dock("properties", bottom);
    dock("problems", bottom);
    ImGui::DockBuilderFinish(dockspace);
}

} // namespace kuml
