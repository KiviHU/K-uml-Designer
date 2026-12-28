#include "i18n/translator.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"
#include "ui/settings/settings_window.h"
#include "ui/theme/widgets.h"

#include <algorithm>
#include <numeric>

namespace kuml {

namespace {

// The result of the latest validation, the most severe first.
class ProblemsPanel : public Panel {
public:
    std::string id() const override { return "problems"; }

    void draw(AppContext& context) override {
        const std::vector<Diagnostic>& found = context.diagnostics;
        if (found.empty()) {
            ImGui::TextDisabled("%s", tr("panel.problems.empty"));
            return;
        }
        const auto count = [&](Severity s) { return std::to_string(std::ranges::count(found, s, &Diagnostic::severity)); };
        ImGui::TextUnformatted(tr("panel.problems.summary", {{"errors", count(Severity::Error)},
                                                              {"warnings", count(Severity::Warning)},
                                                              {"infos", count(Severity::Info)}}).c_str());

        std::vector<std::size_t> order(found.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::ranges::stable_sort(order, std::ranges::greater{}, [&](std::size_t i) { return found[i].severity; });

        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                          ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
        if (!ImGui::BeginTable("problems", 4, flags))
            return;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(tr("panel.problems.severity"), ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn(tr("panel.problems.message"), ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn(tr("panel.problems.element"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(tr("panel.problems.rule"), ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        for (const std::size_t i : order)
            drawRow(context, found[i], static_cast<int>(i));
        ImGui::EndTable();
    }

private:
    static void drawRow(AppContext& context, const Diagnostic& problem, int id) {
        const ElementId culprit = problem.elements.empty() ? ElementId{} : problem.elements.front();
        const Element* element = context.project.find(culprit); // may be gone since the validation
        const std::string message = tr(problem.messageKey, problem.args);
        std::string name;
        if (element) {
            name = displayName(context.project, culprit);
            if (name.empty())
                name = typeName(element->kind);
        }

        ImGui::TableNextRow();
        ImGui::PushID(id);
        // The long texts wrap, so the clickable row must be as high as the higher one.
        ImGui::TableSetColumnIndex(1);
        float height = ImGui::CalcTextSize(message.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y;
        ImGui::TableSetColumnIndex(2);
        height = std::max(height, ImGui::CalcTextSize(name.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y);

        ImGui::TableSetColumnIndex(0);
        const bool selected = element && context.selection.element == culprit;
        const ImVec4 color = selected ? ImGui::GetStyleColorVec4(ImGuiCol_Text) // readable on the selection
                                      : toImGui(severityColor(context.settings.theme, problem.severity));
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        const bool clicked = ImGui::Selectable(severityName(problem.severity), selected,
                                               ImGuiSelectableFlags_SpanAllColumns, {0, height});
        ImGui::PopStyleColor();
        if (clicked && context.project.find(problem.diagram)) {
            selectDiagram(context, problem.diagram);
            context.selection.element = element ? culprit : ElementId{};
            context.selection.views = {problem.views.begin(), problem.views.end()};
            context.canvases[problem.diagram].reveal(context.selection.views);
        } else if (clicked && element) {
            revealElement(context, culprit);
        }
        ImGui::TableSetColumnIndex(1);
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::TableSetColumnIndex(2);
        ImGui::TextWrapped("%s", name.c_str());
        ImGui::TableSetColumnIndex(3);
        ImGui::TextUnformatted(problem.ruleId.c_str());
        ImGui::PopID();
    }
};

} // namespace

std::unique_ptr<Panel> createProblemsPanel() { return std::make_unique<ProblemsPanel>(); }

} // namespace kuml
