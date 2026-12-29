#include "ui/settings/settings_window.h"

#include "i18n/translator.h"
#include "ui/theme/widgets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace kuml {

namespace {

constexpr std::array kSeverities{Severity::Error, Severity::Warning, Severity::Info, Severity::Off};

void label(const char* text) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text);
    ImGui::TableNextColumn();
}

void drawLanguage(AppContext& context) {
    const Translator& t = translator();
    std::string& language = context.settings.language;
    // Each language under its own name, so that everyone finds theirs.
    const std::string system =
        tr("settings.language.system", {{"language", t.textIn(context.systemLanguage, "language.name")}});
    const auto name = [&](const std::string& code) {
        return code.empty() ? system.c_str() : t.textIn(code, "language.name");
    };
    std::vector<std::string> codes = t.languages();
    codes.insert(codes.begin(), std::string());
    float width = 0;
    for (const std::string& code : codes)
        width = std::max(width, comboWidth(name(code)));
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo("##language", name(language))) {
        for (const std::string& code : codes) {
            const std::string item = std::string(name(code)) + "###" + code;
            if (ImGui::Selectable(item.c_str(), code == language))
                language = code;
        }
        ImGui::EndCombo();
    }
}

void drawTheme(Settings& settings) {
    if (ImGui::RadioButton(tr("app.theme.dark"), settings.theme == ThemeId::Dark))
        settings.theme = ThemeId::Dark;
    ImGui::SameLine();
    if (ImGui::RadioButton(tr("app.theme.light"), settings.theme == ThemeId::Light))
        settings.theme = ThemeId::Light;
}

void drawAccent(Settings& settings) {
    Color& accent = settings.accent();
    std::array<float, 3> rgb{accent.r, accent.g, accent.b};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    if (ImGui::ColorEdit3("##accent", rgb.data(), ImGuiColorEditFlags_DisplayHex)) {
        // Whole steps of 1/255, which is what the settings file stores.
        const auto step = [](float v) { return std::round(std::clamp(v, 0.0f, 1.0f) * 255.0f) / 255.0f; };
        accent = {step(rgb[0]), step(rgb[1]), step(rgb[2]), 1.0f};
    }
    ImGui::SameLine();
    const Color standard = defaultAccent(settings.theme);
    ImGui::BeginDisabled(accent == standard);
    if (ImGui::Button(tr("settings.accent.reset")))
        accent = standard;
    ImGui::EndDisabled();
}

// A piece of a diagram in the colours and with the grid of the theme.
void drawPreview(const Settings& settings) {
    const DiagramColors colors = diagramColors(settings);
    const GridLook grid = gridLook(settings.theme);
    const auto u32 = [](const Color& c) { return ImGui::ColorConvertFloat4ToU32(toImGui(c)); };
    const ImVec2 size{std::max(ImGui::GetContentRegionAvail().x, 280.0f), 120.0f};
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max{min.x + size.x, min.y + size.y};
    ImGui::Dummy(size);

    ImDrawList& draw = *ImGui::GetWindowDrawList();
    draw.PushClipRect(min, max, true);
    draw.AddRectFilled(min, max, u32(colors.background));
    for (float x = min.x + grid.spacing; x < max.x; x += grid.spacing) {
        if (grid.style == GridStyle::Lines)
            draw.AddLine({x, min.y}, {x, max.y}, u32(colors.grid));
        else
            for (float y = min.y + grid.spacing; y < max.y; y += grid.spacing)
                draw.AddRectFilled({x - 1, y - 1}, {x + 1, y + 1}, u32(colors.grid));
    }
    if (grid.style == GridStyle::Lines)
        for (float y = min.y + grid.spacing; y < max.y; y += grid.spacing)
            draw.AddLine({min.x, y}, {max.x, y}, u32(colors.grid));

    const auto node = [&](float x, const char* name, bool selected) {
        const ImVec2 a{x, min.y + 30};
        const ImVec2 b{x + 100, min.y + 90};
        const float header = a.y + ImGui::GetTextLineHeight() + 8;
        draw.AddRectFilled(a, b, u32(colors.nodeFill));
        draw.AddRectFilled(a, {b.x, header}, u32(colors.headerFill));
        draw.AddLine({a.x, header}, {b.x, header}, u32(colors.nodeBorder));
        draw.AddRect(a, b, u32(selected ? colors.selection : colors.nodeBorder), 0.0f, selected ? 2.0f : 1.0f);
        const float width = ImGui::CalcTextSize(name).x;
        draw.AddText({a.x + (100 - width) / 2, a.y + 4}, u32(colors.text), name);
    };
    draw.AddLine({min.x + 120, min.y + 70}, {max.x - 120, min.y + 70}, u32(colors.edge), 1.5f);
    node(min.x + 20, "A", true); // names of model elements are not translated
    node(max.x - 120, "B", false);
    draw.PopClipRect();
    draw.AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border));
}

void drawRules(AppContext& context) {
    const auto& rules = context.rules.rules();
    if (rules.empty()) {
        ImGui::TextDisabled("%s", tr("settings.rules.empty"));
        return;
    }
    float comboSize = 0;
    for (const Severity s : kSeverities)
        comboSize = std::max(comboSize, comboWidth(severityName(s)));

    constexpr ImGuiTableFlags flags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY;
    // Ten rows, fewer in a low window: else the settings would not fit into it.
    const float row = ImGui::GetFrameHeightWithSpacing();
    const float height = std::min(row * std::min(static_cast<float>(rules.size()) + 1.5f, 10.0f),
                                  std::max(row * 4.0f, ImGui::GetMainViewport()->WorkSize.y * 0.35f));
    if (!ImGui::BeginTable("rules", 5, flags, {ImGui::GetFontSize() * 50.0f, height}))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(tr("settings.rules.id"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(tr("settings.rules.title"), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(tr("settings.rules.reference"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(tr("settings.rules.severity"), ImGuiTableColumnFlags_WidthFixed, comboSize);
    ImGui::TableSetupColumn("##reset", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();
    for (const auto& rule : rules) {
        const std::string id = rule->id();
        const auto changed = context.settings.rules.find(id);
        const Severity current =
            changed != context.settings.rules.end() ? changed->second : rule->defaultSeverity();

        ImGui::TableNextRow();
        ImGui::PushID(id.c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(id.c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextWrapped("%s", tr(rule->titleKey()));
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(rule->reference().c_str());
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(comboSize);
        if (ImGui::BeginCombo("##severity", severityName(current))) {
            for (const Severity s : kSeverities) {
                if (!ImGui::Selectable(severityName(s), s == current))
                    continue;
                // Only deviations are stored, so a default can still change later.
                if (s == rule->defaultSeverity())
                    context.settings.rules.erase(id);
                else
                    context.settings.rules[id] = s;
            }
            ImGui::EndCombo();
        }
        ImGui::TableNextColumn();
        ImGui::BeginDisabled(!context.settings.rules.contains(id));
        if (ImGui::Button(tr("settings.rules.reset")))
            context.settings.rules.erase(id);
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::EndTable();

    ImGui::BeginDisabled(context.settings.rules.empty());
    if (ImGui::Button(tr("settings.rules.reset_all")))
        context.settings.rules.clear();
    ImGui::EndDisabled();
}

} // namespace

const char* severityName(Severity severity) {
    switch (severity) {
    case Severity::Error: return tr("settings.severity.error");
    case Severity::Warning: return tr("settings.severity.warning");
    case Severity::Info: return tr("settings.severity.info");
    case Severity::Off: break;
    }
    return tr("settings.severity.off");
}

void drawSettingsWindow(AppContext& context, bool& open) {
    if (!open)
        return;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, {0.5f, 0.5f});
    const std::string title = std::string(tr("settings.title")) + "###settings";
    if (ImGui::Begin(title.c_str(), &open,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) {
        if (ImGui::BeginTable("general", 2, ImGuiTableFlags_SizingFixedFit)) {
            label(tr("settings.language"));
            drawLanguage(context);
            label(tr("settings.theme"));
            drawTheme(context.settings);
            label(tr("settings.accent"));
            drawAccent(context.settings);
            ImGui::EndTable();
        }
        drawPreview(context.settings);
        ImGui::SeparatorText(tr("settings.rules"));
        drawRules(context);
    }
    ImGui::End();
}

} // namespace kuml
