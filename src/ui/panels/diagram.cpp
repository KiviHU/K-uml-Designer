#include "i18n/translator.h"
#include "ui/panels/edit_actions.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"
#include "ui/theme/icons.h"
#include "ui/theme/theme.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <functional>

namespace kuml {

namespace {

// One tab per open diagram, with its canvas below.
class DiagramPanel : public Panel {
public:
    std::string id() const override { return "diagram"; }

    void draw(AppContext& context) override {
        drawDeletionDialog(context);
        std::erase_if(context.openDiagrams, [&](DiagramId id) { return !context.project.find(id); });
        const DiagramId active = context.selection.diagram;
        if (context.project.find(active) && std::ranges::find(context.openDiagrams, active) == context.openDiagrams.end())
            context.openDiagrams.push_back(active);
        if (context.openDiagrams.empty()) {
            wanted_ = {};
            drawEmpty(context);
            return;
        }
        drawTabs(context);
        if (const Diagram* diagram = context.project.find(context.selection.diagram))
            drawDiagram(context, *diagram);
    }

private:
    static void drawEmpty(AppContext& context) {
        ImGui::TextWrapped("%s", tr("panel.diagram.create"));
        ImGui::Spacing();
        for (const DiagramKind kind : {DiagramKind::Class, DiagramKind::UseCase, DiagramKind::StateMachine,
                                       DiagramKind::Activity, DiagramKind::Sequence}) {
            const std::string name = typeName(kind);
            const bool pressed = ImGui::Button((iconLabel(name) + "###" + name).c_str());
            itemIcon(iconFor(kind), ImGui::GetColorU32(ImGuiCol_Text));
            if (pressed) {
                createDiagram(context, kind, context.selection.element);
                return;
            }
        }
    }

    void drawTabs(AppContext& context) {
        // Others may activate a diagram, for example the explorer. ImGui needs a
        // few frames to follow; until then its own active tab means nothing.
        if (context.selection.diagram != shown_)
            wanted_ = context.selection.diagram;
        constexpr ImGuiTabBarFlags flags = ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_TabListPopupButton |
                                           ImGuiTabBarFlags_FittingPolicyScroll;
        DiagramId front;
        DiagramId closed;
        // A stripe in the accent colour above the selected tab, in both themes.
        ImGui::PushStyleVar(ImGuiStyleVar_TabBarOverlineSize, std::max(3.0f, std::round(ImGui::GetFontSize() * 0.2f)));
        if (ImGui::BeginTabBar("diagrams", flags | ImGuiTabBarFlags_DrawSelectedOverline)) {
            for (const DiagramId id : context.openDiagrams) {
                const Diagram& diagram = context.project.get(id);
                const std::string label = (diagram.name.empty() ? typeName(diagram.kind) : diagram.name) +
                                          "###diagram" + std::to_string(id.value);
                bool keep = true;
                if (ImGui::BeginTabItem(label.c_str(), &keep,
                                        id == wanted_ ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None)) {
                    front = id;
                    ImGui::EndTabItem();
                }
                if (!keep)
                    closed = id;
            }
            ImGui::EndTabBar();
        }
        ImGui::PopStyleVar();
        if (closed) {
            const auto it = std::ranges::find(context.openDiagrams, closed);
            const auto next = context.openDiagrams.erase(it);
            if (context.selection.diagram == closed) {
                const auto& open = context.openDiagrams;
                selectDiagram(context, open.empty() ? DiagramId{} : next == open.end() ? open.back() : *next);
                wanted_ = context.selection.diagram;
            }
        } else if (wanted_) {
            if (front == wanted_)
                wanted_ = {};
        } else if (front && front != context.selection.diagram) {
            selectDiagram(context, front);
        }
        shown_ = context.selection.diagram;
    }

    static ElementId elementOf(const Diagram& diagram, ViewId view) {
        if (const auto node = diagram.nodes.find(view); node != diagram.nodes.end())
            return node->second.element;
        const auto edge = diagram.edges.find(view);
        return edge == diagram.edges.end() ? ElementId{} : edge->second.element;
    }

    static void drawDiagram(AppContext& context, const Diagram& diagram) {
        const DiagramType* type = context.diagramTypes.find(diagram.kind);
        if (!type) {
            ImGui::TextWrapped("%s", tr("panel.diagram.no_type"));
            return;
        }
        std::optional<Command> chosen;
        bool first = true;
        for (const Command command : {Command::Back, Command::Forward, Command::FitToContent, Command::Arrange,
                                      Command::ZoomToFit}) {
            if (!first)
                ImGui::SameLine();
            first = false;
            if (commandButton(context, command))
                chosen = command;
        }

        const auto [entry, isNew] = context.canvases.try_emplace(diagram.id);
        Canvas& canvas = entry->second;
        if (isNew)
            canvas.zoomToFit();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%d%%", static_cast<int>(canvas.viewport().zoom * 100.0f + 0.5f));

        canvas.options().gridStyle = gridLook(context.settings.theme).style;
        const DiagramColors colors = diagramColors(context.settings);
        std::function<void()> action; // chosen in the menu, run once the canvas is drawn
        const auto menu = [&] {
            if (context.selection.views.size() == 1) {
                const ElementId element = elementOf(diagram, *context.selection.views.begin());
                linkMenu(context, element, action);
                newLinkedDiagramMenu(context, element, action);
            }
            for (const Command command : {Command::FitToContent, Command::RemoveView, Command::Delete})
                if (commandMenuItem(context, command))
                    chosen = command;
        };
        const CanvasEvents events = canvas.draw(diagram.id, {context.project, context.stack, context.selection, *type,
                                                             colors, context.activeTool, menu});
        if (events.toolFinished)
            context.activeTool.clear();
        if (events.doubleClicked)
            context.openProperties = events.doubleClicked;
        if (chosen)
            runEditCommand(context, *chosen);
        if (action)
            action();
    }

    DiagramId shown_;  // active when the panel was last drawn
    DiagramId wanted_; // chosen elsewhere, not yet in front
};

} // namespace

std::unique_ptr<Panel> createDiagramPanel() { return std::make_unique<DiagramPanel>(); }

} // namespace kuml
