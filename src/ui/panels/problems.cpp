#include "ui/panels/problems.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "i18n/translator.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"
#include "ui/settings/settings_window.h"
#include "ui/theme/widgets.h"

#include <algorithm>
#include <array>
#include <exception>
#include <numeric>

namespace kuml {

namespace {

const Rule* findRule(const AppContext& context, const std::string& id) {
    for (const auto& rule : context.rules.rules())
        if (rule->id() == id)
            return rule.get();
    return nullptr;
}

std::vector<Diagnostic> problemsOf(const Project& project, const Rule& rule) {
    std::vector<Diagnostic> found;
    rule.check(project, found);
    return found;
}

// Equal for two checks that found the same problem.
bool sameProblem(const Diagnostic& a, const Diagnostic& b) {
    return a.messageKey == b.messageKey && a.args == b.args && a.elements == b.elements && a.diagram == b.diagram &&
           a.views == b.views;
}

// Runs `change` in one transaction and returns what it returns: the number of
// fixes. A fix that throws is reported and leaves the project as it was.
template <class Change> std::size_t runFixes(AppContext& context, Change&& change) {
    std::size_t done = 0;
    context.validateNow = true; // also if nothing changes: the list was outdated
    try {
        context.stack.breakMerge();
        Transaction tx(context.project);
        done = change(tx);
        if (done == 0)
            return 0;
        updateDiagrams(tx, context.diagramTypes, ImGuiTextMeasurer());
        if (!tx.commit(context.stack, "panel.problems.edit_fix"))
            return 0;
    } catch (const std::exception& e) {
        context.error = tr("panel.problems.fix_failed");
        context.errorDetail = e.what();
        return 0;
    }
    // A fix may have removed what was selected.
    const Diagram* diagram = context.project.find(context.selection.diagram);
    std::erase_if(context.selection.views, [&](ViewId view) {
        return !diagram || (!diagram->nodes.contains(view) && !diagram->edges.contains(view));
    });
    if (!context.project.find(context.selection.element))
        context.selection.element = {};
    return done;
}

// The result of the latest validation, the most severe first.
class ProblemsPanel : public Panel {
public:
    std::string id() const override { return "problems"; }

    void draw(AppContext& context) override {
        const std::vector<Diagnostic>& found = context.diagnostics;
        drawToolbar(context);
        if (found.empty()) {
            ImGui::TextDisabled("%s", tr("panel.problems.empty"));
            return;
        }

        std::vector<std::size_t> order(found.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::erase_if(order, [&](std::size_t i) { return !shown_[static_cast<std::size_t>(found[i].severity)]; });
        if (order.empty()) {
            ImGui::TextDisabled("%s", tr("panel.problems.filtered"));
            return;
        }
        std::ranges::stable_sort(order, std::ranges::greater{}, [&](std::size_t i) { return found[i].severity; });

        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                          ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
        if (!ImGui::BeginTable("problems", 5, flags))
            return;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(tr("panel.problems.severity"), ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn(tr("panel.problems.message"), ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn(tr("panel.problems.element"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(tr("panel.problems.rule"), ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("##fix", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();

        std::map<std::string, std::size_t> fixable;
        for (const Diagnostic& d : found)
            if (d.fix)
                ++fixable[d.ruleId];
        // The list must not change while it is drawn, so fixes run afterwards.
        Request request;
        for (const std::size_t i : order)
            drawRow(context, found[i], static_cast<int>(i), fixable, request);
        ImGui::EndTable();

        if (request.one)
            applyFix(context, *request.one);
        else if (!request.rule.empty())
            applyFixes(context, request.rule);
    }

private:
    struct Request {
        const Diagnostic* one = nullptr;
        std::string rule; // all problems of this rule
    };

    std::array<bool, 4> shown_{true, true, true, true}; // by Severity

    void drawToolbar(AppContext& context) {
        if (ImGui::Button(tr("panel.problems.validate")))
            context.validateNow = true;
        constexpr std::array<std::pair<Severity, const char*>, 3> kFilters{{
            {Severity::Error, "panel.problems.errors"},
            {Severity::Warning, "panel.problems.warnings"},
            {Severity::Info, "panel.problems.infos"},
        }};
        for (const auto& [severity, key] : kFilters) {
            const auto count = std::ranges::count(context.diagnostics, severity, &Diagnostic::severity);
            const std::string label = tr(key, {{"count", std::to_string(count)}}) + "###" + key;
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, toImGui(severityColor(context.settings.theme, severity)));
            ImGui::Checkbox(label.c_str(), &shown_[static_cast<std::size_t>(severity)]);
            ImGui::PopStyleColor();
        }
    }

    // The title of the rule and where in UML it comes from.
    static void ruleTooltip(const AppContext& context, const std::string& ruleId) {
        const Rule* rule = findRule(context, ruleId);
        if (!rule || !ImGui::BeginItemTooltip())
            return;
        ImGui::TextUnformatted(tr(rule->titleKey()));
        const std::string clause = rule->reference();
        ImGui::TextDisabled("%s", clause.empty() ? tr("panel.problems.own_rule")
                                                 : tr("panel.problems.clause", {{"clause", clause}}).c_str());
        ImGui::EndTooltip();
    }

    static void drawRow(AppContext& context, const Diagnostic& problem, int id,
                        const std::map<std::string, std::size_t>& fixable, Request& request) {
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
                                               ImGuiSelectableFlags_SpanAllColumns |
                                                   ImGuiSelectableFlags_AllowOverlap,
                                               {0, height});
        ImGui::PopStyleColor();
        ruleTooltip(context, problem.ruleId);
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
        ImGui::TableSetColumnIndex(4);
        if (problem.fix) {
            if (ImGui::SmallButton(tr("panel.problems.fix")))
                request.one = &problem;
            if (const auto same = fixable.find(problem.ruleId); same != fixable.end() && same->second > 1) {
                ImGui::SameLine();
                if (ImGui::SmallButton(tr("panel.problems.fix_all")))
                    request.rule = problem.ruleId;
                ImGui::SetItemTooltip("%s", tr("panel.problems.fix_all.help", {{"rule", problem.ruleId}}).c_str());
            }
        }
        ImGui::PopID();
    }
};

} // namespace

bool applyFix(AppContext& context, const Diagnostic& problem) {
    const Rule* rule = findRule(context, problem.ruleId);
    if (!rule)
        return false;
    return runFixes(context, [&](Transaction& tx) -> std::size_t {
        for (const Diagnostic& now : problemsOf(tx.project(), *rule))
            if (now.fix && sameProblem(now, problem)) {
                now.fix(tx);
                return 1;
            }
        return 0;
    }) != 0;
}

std::size_t applyFixes(AppContext& context, const std::string& ruleId) {
    const Rule* rule = findRule(context, ruleId);
    if (!rule)
        return 0;
    return runFixes(context, [&](Transaction& tx) {
        std::vector<Diagnostic> found = problemsOf(tx.project(), *rule);
        // Fixes that did not help are not run again, and two fixes that undo
        // each other cannot run for ever.
        std::vector<Diagnostic> useless;
        const std::size_t most = 2 * found.size() + 16;
        std::size_t done = 0;
        while (done < most) {
            const auto next = std::ranges::find_if(found, [&](const Diagnostic& d) {
                return d.fix && std::ranges::none_of(useless, [&](const Diagnostic& u) { return sameProblem(u, d); });
            });
            if (next == found.end())
                break;
            const Diagnostic current = *next;
            const auto copies = [&] {
                return std::ranges::count_if(found, [&](const Diagnostic& d) { return sameProblem(d, current); });
            };
            const auto before = copies();
            current.fix(tx);
            ++done;
            found = problemsOf(tx.project(), *rule);
            if (copies() >= before)
                useless.push_back(current);
        }
        return done;
    });
}

std::unique_ptr<Panel> createProblemsPanel() { return std::make_unique<ProblemsPanel>(); }

} // namespace kuml
