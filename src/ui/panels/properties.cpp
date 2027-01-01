#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "i18n/translator.h"
#include "ui/dialogs/element_form.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"
#include "ui/theme/icons.h"
#include "ui/theme/theme.h"

#include <imgui.h>

#include <string>
#include <utility>

namespace kuml {

namespace {

// Edits the selected element, or the active diagram if nothing is selected.
// Each finished edit is applied at once.
class PropertiesPanel : public Panel {
public:
    std::string id() const override { return "properties"; }

    void draw(AppContext& context) override {
        const Project& project = context.project;
        Form form(context, context.project, context.stack, state_, true);
        form.drawNotice();
        if (const Element* element = project.find(context.selection.element)) {
            const std::string name = displayName(project, element->id);
            title(iconFor(project, *element), typeName(element->kind) + (name.empty() ? "" : ": " + name));
            drawElementForm(form, element->id);
        } else if (!context.selection.views.empty()) {
            form.hint(context.selection.views.size() > 1 ? "properties.several" : "properties.no_element");
        } else if (const Diagram* diagram = project.find(context.selection.diagram)) {
            title(iconFor(diagram->kind), typeName(diagram->kind));
            drawDiagramForm(form, diagram->id);
        } else {
            form.hint("properties.nothing");
        }
        const MenuAction action = actionButtons(context);
        form.finish();
        if (action.apply) {
            Transaction tx(context.project);
            if (action.apply(tx)) {
                updateDiagrams(tx, context.diagramTypes, ImGuiTextMeasurer());
                context.stack.breakMerge();
                tx.commit(context.stack, action.labelKey);
            }
        }
    }

private:
    // What changes the drawing rather than the element, like a new partition
    // beside the selected one. Returns the chosen action.
    static MenuAction actionButtons(const AppContext& context) {
        MenuAction chosen;
        const Diagram* diagram = context.project.find(context.selection.diagram);
        const DiagramType* type = diagram ? context.diagramTypes.find(diagram->kind) : nullptr;
        const auto& views = context.selection.views;
        if (!type || views.size() > 1 || (views.empty() && context.selection.element))
            return chosen;
        bool first = true;
        for (const MenuAction& action :
             type->menuActions(context.project, *diagram, views.empty() ? ViewId{} : *views.begin())) {
            if (!action.inProperties)
                continue;
            if (std::exchange(first, false))
                ImGui::SeparatorText(tr("properties.on_diagram"));
            ImGui::BeginDisabled(!action.enabled);
            if (ImGui::Button((std::string(tr(action.labelKey)) + "###" + action.labelKey).c_str()))
                chosen = action;
            ImGui::EndDisabled();
        }
        return chosen;
    }

    static void title(Icon icon, const std::string& text) {
        ImGui::PushFont(fontFor(FontStyle::Bold), 0.0f);
        ImGui::PushTextWrapPos(0.0f);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::TextUnformatted(iconLabel(text).c_str());
        iconAt(icon, at, ImGui::GetColorU32(ImGuiCol_Text));
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }

    FormState state_;
};

} // namespace

std::unique_ptr<Panel> createPropertiesPanel() { return std::make_unique<PropertiesPanel>(); }

} // namespace kuml
