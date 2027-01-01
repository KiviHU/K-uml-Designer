#include "ui/dialogs/insert_dialog.h"

#include "i18n/translator.h"
#include "ui/document.h"
#include "ui/panels/selecting.h"
#include "ui/theme/icons.h"
#include "ui/theme/widgets.h"

#include <imgui.h>

#include <algorithm>
#include <string>

namespace kuml {

void drawInsertDialog(AppContext& context) {
    const std::string title = std::string(tr("app.insert.title")) + "###insert";
    // The report of the same file is read first; see Application::drawUnsavedDialog().
    const bool message = !context.error.empty() || !context.report.summary.empty();
    if (context.insertion && !message && !ImGui::IsPopupOpen(title.c_str()))
        ImGui::OpenPopup(title.c_str());
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    if (!context.insertion) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    InsertionOffer& offer = *context.insertion;
    const auto& diagrams = offer.project.diagrams();
    const float unit = ImGui::GetFontSize();
    ImGui::PushTextWrapPos(unit * 30.0f);
    ImGui::TextUnformatted(
        tr(diagrams.empty() ? "app.insert.no_diagrams" : "app.insert.question", {{"file", offer.name}}).c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();

    if (!diagrams.empty()) {
        if (ImGui::Button(tr("app.insert.all")))
            for (const auto& [id, diagram] : diagrams)
                offer.chosen.insert(id);
        ImGui::SameLine();
        if (ImGui::Button(tr("app.insert.none")))
            offer.chosen.clear();
        const float row = ImGui::GetFrameHeightWithSpacing();
        const float rows = std::min(static_cast<float>(diagrams.size()) + 0.5f, 12.0f);
        if (ImGui::BeginChild("diagrams", {unit * 30.0f, row * rows}, ImGuiChildFlags_Borders))
            for (const auto& [id, diagram] : diagrams) {
                ImGui::PushID(static_cast<int>(id.value));
                bool chosen = offer.chosen.contains(id);
                const std::string type = typeName(diagram.kind);
                const ImVec2 at = ImGui::GetCursorScreenPos();
                if (ImGui::Checkbox((iconLabel(diagram.name.empty() ? type : diagram.name) + "###chosen").c_str(),
                                    &chosen)) {
                    if (chosen)
                        offer.chosen.insert(id);
                    else
                        offer.chosen.erase(id);
                }
                const ImGuiStyle& style = ImGui::GetStyle();
                iconAt(iconFor(diagram.kind),
                       {at.x + ImGui::GetFrameHeight() + style.ItemInnerSpacing.x, at.y + style.FramePadding.y},
                       ImGui::GetColorU32(ImGuiCol_Text));
                if (!diagram.name.empty()) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", type.c_str());
                }
                ImGui::PopID();
            }
        ImGui::EndChild();
    }

    ImGui::BeginDisabled(!diagrams.empty() && offer.chosen.empty());
    const bool accept = accentButton(context.settings, tr("app.insert.accept"));
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool cancel = ImGui::Button(tr("app.unsaved.cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (accept || cancel)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (accept)
        insertChosen(context);
    else if (cancel)
        context.insertion.reset();
}

} // namespace kuml
