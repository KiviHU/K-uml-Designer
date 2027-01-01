#include "i18n/translator.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"
#include "ui/theme/icons.h"
#include "ui/theme/widgets.h"

#include <algorithm>

namespace kuml {

namespace {

// The tools of the active diagram. Exactly one is active: context.activeTool,
// where the empty id is "select and move".
class ToolboxPanel : public Panel {
public:
    std::string id() const override { return "toolbox"; }

    void draw(AppContext& context) override {
        const Diagram* diagram = context.project.find(context.selection.diagram);
        if (!diagram) {
            context.activeTool.clear();
            ImGui::TextWrapped("%s", tr("panel.toolbox.no_diagram"));
            return;
        }
        ImGui::PushFont(fontFor(FontStyle::Bold), 0.0f);
        ImGui::TextWrapped("%s", typeName(diagram->kind).c_str());
        ImGui::PopFont();

        const DiagramType* type = context.diagramTypes.find(diagram->kind);
        const std::vector<Tool> tools = type ? type->tools() : std::vector<Tool>();
        // The diagram may have changed since the tool was chosen.
        if (std::ranges::find(tools, context.activeTool, &Tool::id) == tools.end())
            context.activeTool.clear();

        drawTool(context, {"", "panel.toolbox.select"});
        if (tools.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", tr("panel.toolbox.no_tools"));
            ImGui::PopStyleColor();
        }
        for (const bool edges : {false, true}) {
            bool first = true;
            for (const Tool& tool : tools) {
                if (tool.isEdge != edges)
                    continue;
                if (first)
                    ImGui::SeparatorText(tr(edges ? "panel.toolbox.relationships" : "panel.toolbox.elements"));
                first = false;
                drawTool(context, tool);
            }
        }
    }

private:
    static void drawTool(AppContext& context, const Tool& tool) {
        const std::string text = iconLabel(tr(tool.labelKey));
        const std::string label = text + "###tool:" + tool.id;
        const bool active = context.activeTool == tool.id;
        const float width = ImGui::GetContentRegionAvail().x;
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, {0.0f, 0.5f});
        const bool pressed = active ? accentButton(context.settings, label.c_str(), {width, 0})
                                    : ImGui::Button(label.c_str(), {width, 0});
        ImGui::PopStyleVar();
        itemIcon(iconForTool(tool.id), active ? ImGui::GetColorU32(toImGui(accentShades(context.settings).text))
                                              : ImGui::GetColorU32(ImGuiCol_Text));
        if (pressed)
            context.activeTool = tool.id;
        // The user can make the panel narrower than the text.
        if (ImGui::CalcTextSize(text.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f > width)
            ImGui::SetItemTooltip("%s", tr(tool.labelKey));
    }
};

} // namespace

std::unique_ptr<Panel> createToolboxPanel() { return std::make_unique<ToolboxPanel>(); }

} // namespace kuml
