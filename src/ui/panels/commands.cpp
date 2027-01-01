#include "ui/panels/commands.h"

#include "i18n/translator.h"
#include "ui/panels/navigation.h"

#include <imgui.h>

#include <array>

namespace kuml {

namespace {

struct Entry {
    Command command;
    const char* labelKey;
    ImGuiKeyChord chord = 0;
    ImGuiKeyChord alternative = 0;
    bool repeats = false; // while the keys are held down
};

constexpr ImGuiKeyChord kCtrl = ImGuiMod_Ctrl;
constexpr ImGuiKeyChord kCtrlShift = ImGuiMod_Ctrl | ImGuiMod_Shift;

// In the order of Command.
constexpr std::array<Entry, 19> kEntries{{
    {Command::NewProject, "app.menu.file.new", kCtrl | ImGuiKey_N},
    {Command::Open, "app.menu.file.open", kCtrl | ImGuiKey_O},
    {Command::Save, "app.menu.file.save", kCtrl | ImGuiKey_S},
    {Command::SaveAs, "app.menu.file.save_as", kCtrlShift | ImGuiKey_S},
    {Command::ImportXmi, "app.menu.file.import_xmi"},
    {Command::ExportXmi, "app.menu.file.export_xmi"},
    {Command::Insert, "app.menu.file.insert"},
    {Command::Settings, "app.menu.file.settings"},
    {Command::Quit, "app.menu.file.quit"},
    {Command::Undo, "app.menu.edit.undo", kCtrl | ImGuiKey_Z, 0, true},
    {Command::Redo, "app.menu.edit.redo", kCtrl | ImGuiKey_Y, kCtrlShift | ImGuiKey_Z, true},
    {Command::Delete, "app.menu.edit.delete", ImGuiKey_Delete},
    {Command::RemoveView, "app.menu.edit.remove_view", ImGuiMod_Shift | ImGuiKey_Delete},
    {Command::FitToContent, "app.menu.diagram.fit", kCtrlShift | ImGuiKey_F},
    {Command::Arrange, "app.menu.diagram.arrange", kCtrl | ImGuiKey_L},
    {Command::ZoomToFit, "canvas.menu.zoom_to_fit", kCtrl | ImGuiKey_0},
    {Command::Back, "navigation.back", ImGuiMod_Alt | ImGuiKey_LeftArrow},
    {Command::Forward, "navigation.forward", ImGuiMod_Alt | ImGuiKey_RightArrow},
    {Command::Validate, "panel.problems.validate", ImGuiKey_F7},
}};

const Entry& entry(Command command) { return kEntries[static_cast<std::size_t>(command)]; }

} // namespace

bool isAvailable(const AppContext& context, Command command) {
    const Diagram* diagram = context.project.find(context.selection.diagram);
    switch (command) {
    case Command::NewProject: case Command::Settings: case Command::Quit:
    case Command::Open: case Command::Save: case Command::SaveAs:
    case Command::ImportXmi: case Command::ExportXmi: case Command::Insert:
    case Command::Validate:
        return true;
    case Command::Undo: return context.stack.canUndo();
    case Command::Redo: return context.stack.canRedo();
    case Command::Delete:
        return (diagram && !context.selection.views.empty()) ||
               (context.project.find(context.selection.element) && context.selection.element != context.project.root());
    case Command::RemoveView: return diagram && !context.selection.views.empty();
    case Command::FitToContent: case Command::Arrange: case Command::ZoomToFit:
        return diagram && !diagram->nodes.empty() && context.diagramTypes.find(diagram->kind);
    case Command::Back: return canGoBack(context);
    case Command::Forward: return canGoForward(context);
    }
    return false;
}

bool commandMenuItem(const AppContext& context, Command command) {
    const std::string shortcut = shortcutText(command);
    return ImGui::MenuItem(tr(entry(command).labelKey), shortcut.empty() ? nullptr : shortcut.c_str(), false,
                           isAvailable(context, command));
}

bool commandButton(const AppContext& context, Command command) {
    ImGui::BeginDisabled(!isAvailable(context, command));
    const bool pressed = ImGui::Button(tr(entry(command).labelKey));
    ImGui::EndDisabled();
    if (const std::string shortcut = shortcutText(command); !shortcut.empty())
        ImGui::SetItemTooltip("%s", shortcut.c_str());
    return pressed;
}

std::optional<Command> pressedShortcut(const AppContext& context) {
    // An active item is a text field, or something that is being dragged.
    if (ImGui::IsAnyItemActive() ||
        ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        return std::nullopt;
    std::optional<Command> result;
    for (const Entry& e : kEntries) {
        const ImGuiInputFlags flags = ImGuiInputFlags_RouteGlobal | (e.repeats ? ImGuiInputFlags_Repeat : 0);
        // No early exit: every shortcut must be announced to ImGui in every frame.
        for (const ImGuiKeyChord chord : {e.chord, e.alternative})
            if (chord != 0 && ImGui::Shortcut(chord, flags) && isAvailable(context, e.command))
                result = e.command;
    }
    return result;
}

std::string shortcutText(Command command) {
    const ImGuiKeyChord chord = entry(command).chord;
    if (chord == 0)
        return {};
    std::string text;
    if (chord & ImGuiMod_Ctrl)
        text += std::string(tr("app.key.ctrl")) + "+";
    if (chord & ImGuiMod_Alt)
        text += std::string(tr("navigation.key.alt")) + "+";
    if (chord & ImGuiMod_Shift)
        text += std::string(tr("app.key.shift")) + "+";
    const auto key = static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_);
    return text + (key == ImGuiKey_Delete ? tr("app.key.delete") : ImGui::GetKeyName(key));
}

std::string projectName(const AppContext& context) {
    if (context.projectFile.empty())
        return tr("app.untitled");
    const std::u8string name = context.projectFile.stem().u8string();
    return {name.begin(), name.end()};
}

std::string windowTitle(const AppContext& context) {
    return projectName(context) + (context.stack.isModified() ? "* – " : " – ") + tr("app.title");
}

} // namespace kuml
