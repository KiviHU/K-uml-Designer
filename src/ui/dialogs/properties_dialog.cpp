#include "ui/dialogs/properties_dialog.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "i18n/translator.h"
#include "ui/dialogs/draft.h"
#include "ui/dialogs/element_form.h"
#include "ui/panels/selecting.h"
#include "ui/theme/widgets.h"

#include <algorithm>
#include <exception>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

namespace {

class PropertiesDialog {
public:
    PropertiesDialog(const AppContext& context, ElementId element)
        : owner_(&context), element_(element), draft_(context.project) {}

    // False for the dialog of a context or ImGui session that has ended.
    bool belongsTo(const AppContext& context) const {
        return owner_ == &context && ImGui::GetFrameCount() - frame_ <= 1;
    }

    bool draw(AppContext& context) { // false: closed
        frame_ = ImGui::GetFrameCount();
        const Element* shown = draft_.project().find(element_);
        const std::string name = displayName(draft_.project(), element_);
        const std::string title = (shown ? typeName(shown->kind) : std::string(tr("panel.properties"))) +
                                  (name.empty() ? "" : ": " + name) + "###properties_dialog";
        // A message box may have replaced this popup; it comes back afterwards.
        if (!ImGui::IsPopupOpen(title.c_str())) {
            if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
                return true;
            ImGui::OpenPopup(title.c_str());
        }
        const float unit = ImGui::GetFontSize();
        const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({std::min(unit * 46.0f, screen.x * 0.95f), std::min(unit * 34.0f, screen.y * 0.9f)},
                                 ImGuiCond_Appearing);
        ImGui::SetNextWindowSizeConstraints({unit * 18.0f, unit * 12.0f}, screen);
        if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings))
            return true;
        const bool open = drawContent(context);
        if (!open)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return open;
    }

private:
    bool drawContent(AppContext& context) {
        // Escape in a text field or a list only leaves that.
        const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsAnyItemActive() &&
                            ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !wasBusy_;
        const bool gone = !context.project.find(element_);
        const float footer = footerHeight(context, gone);
        Form form(context, draft_.project(), draft_.stack(), state_, false);
        if (ImGui::BeginChild("body", {0, -footer}))
            drawElementForm(form, element_);
        ImGui::EndChild();
        form.finish();
        // A list that is still open takes the next Escape, even without a text field.
        wasBusy_ = ImGui::IsAnyItemActive() || !ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) ||
                   ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        return drawFooter(context, gone) && !escape;
    }

    // Texts above the buttons: what prevents applying.
    std::vector<std::string> messages(const AppContext& context, bool gone) const {
        std::vector<std::string> lines;
        if (gone) {
            lines.emplace_back(tr("properties.dialog.gone"));
        } else if (conflict_) {
            std::string names;
            for (const ElementId id : draft_.conflicts(context.project)) {
                std::string name = displayName(context.project, id);
                if (name.empty())
                    name = displayName(draft_.project(), id);
                if (!name.empty())
                    names += (names.empty() ? "" : ", ") + name;
            }
            lines.push_back(tr("properties.dialog.conflict", {{"names", names.empty() ? "-" : names}}));
        }
        if (state_.rejected)
            lines.emplace_back(tr("properties.dialog.rejected"));
        if (!state_.notice.empty())
            lines.push_back(state_.notice);
        return lines;
    }

    float footerHeight(const AppContext& context, bool gone) const {
        float height = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2.0f;
        const float width = ImGui::GetContentRegionAvail().x;
        for (const std::string& line : messages(context, gone))
            height += ImGui::CalcTextSize(line.c_str(), nullptr, false, width).y + ImGui::GetStyle().ItemSpacing.y;
        return height;
    }

    bool drawFooter(AppContext& context, bool gone) {
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Text, toImGui(severityColor(context.settings.theme, Severity::Error)));
        ImGui::PushTextWrapPos(0.0f);
        for (const std::string& line : messages(context, gone))
            ImGui::TextUnformatted(line.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();

        const bool blocked = gone || conflict_ || state_.rejected;
        bool open = true;
        ImGui::BeginDisabled(blocked);
        if (accentButton(context.settings, (std::string(tr("properties.dialog.ok")) + "###ok").c_str()))
            open = !apply(context);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button((std::string(tr("properties.dialog.cancel")) + "###cancel").c_str()))
            open = false;
        ImGui::SameLine();
        ImGui::BeginDisabled(blocked || !draft_.isChanged());
        if (ImGui::Button((std::string(tr("properties.dialog.apply")) + "###apply").c_str()))
            apply(context);
        ImGui::EndDisabled();
        if (conflict_ && !gone) {
            ImGui::SameLine();
            if (ImGui::Button((std::string(tr("properties.dialog.reload")) + "###reload").c_str())) {
                draft_ = ProjectDraft(context.project);
                state_ = {};
                conflict_ = false;
            }
        }
        return open;
    }

    // True if everything the user wanted is in the project now.
    bool apply(AppContext& context) {
        state_.notice.clear();
        if (!draft_.isChanged())
            return true;
        try {
            const bool applied = draft_.apply(context.project, context.stack, "properties.edit", [&](Transaction& tx) {
                updateDiagrams(tx, context.diagramTypes, ImGuiTextMeasurer());
            });
            conflict_ = !applied;
            if (!applied)
                return false;
        } catch (const std::exception& e) {
            state_.notice = std::string(tr("properties.dialog.failed")) + " " + e.what();
            return false;
        }
        std::set<ElementId> expanded;
        for (const ElementId id : state_.expanded)
            expanded.insert(draft_.applied(id));
        state_.expanded = std::move(expanded);
        return true;
    }

    const AppContext* owner_;
    ElementId element_;
    ProjectDraft draft_;
    FormState state_;
    int frame_ = ImGui::GetFrameCount();
    bool conflict_ = false;
    bool wasBusy_ = true; // a field or a list had the keyboard in the previous frame
};

ElementId elementOf(const Project& project, ViewId view) {
    for (const auto& [id, diagram] : project.diagrams()) { // view ids are unique in the project
        if (const auto node = diagram.nodes.find(view); node != diagram.nodes.end())
            return node->second.element;
        if (const auto edge = diagram.edges.find(view); edge != diagram.edges.end())
            return edge->second.element;
    }
    return {};
}

} // namespace

void drawPropertiesDialog(AppContext& context) {
    // Only one can be open, as it is modal. The context has no place for it.
    static std::optional<PropertiesDialog> dialog;
    if (dialog && !dialog->belongsTo(context))
        dialog.reset();
    if (const ViewId view = std::exchange(context.openProperties, {}); view && !dialog)
        if (const ElementId element = elementOf(context.project, view); context.project.find(element))
            dialog.emplace(context, element);
    if (dialog && !dialog->draw(context))
        dialog.reset();
}

} // namespace kuml
