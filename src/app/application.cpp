#include "app/application.h"

#include "app/dock_layout.h"
#include "diagrams/common/registry.h"
#include "i18n/translator.h"
#include "ui/dialogs/properties_dialog.h"
#include "ui/settings/settings_window.h"
#include "ui/theme/widgets.h"

#include <imgui.h>
#include <imgui_internal.h> // DockBuilder

#include <utility>

namespace kuml {

Application::Application(Settings settings, std::string systemLanguage) : panels_(createPanels()) {
    context_.settings = std::move(settings);
    context_.systemLanguage = std::move(systemLanguage);
    context_.diagramTypes = createDiagramTypes();
    context_.rules = RuleRegistry::createDefault();
    for (auto& panel : panels_)
        panel->visible = !context_.settings.hiddenPanels.contains(panel->id());
}

void Application::openProject(Project project, std::filesystem::path file) {
    context_.project = std::move(project);
    context_.projectFile = std::move(file);
    context_.stack.clear();
    context_.selection = {};
    context_.activeTool.clear();
    context_.diagnostics.clear();
    context_.openProperties = {};
}

void Application::run(Command command) {
    switch (command) {
    case Command::NewProject:
    case Command::Quit:
        if (context_.stack.isModified())
            waiting_ = command;
        else
            discardAndRun(command);
        break;
    case Command::Settings: settingsOpen_ = true; break;
    case Command::Undo: context_.stack.undo(context_.project); break;
    case Command::Redo: context_.stack.redo(context_.project); break;
    case Command::Open: case Command::Save: case Command::SaveAs: // TODO(A): file dialog, loadKuml, saveKuml
    case Command::ImportXmi: case Command::ExportXmi:             // TODO(D): io/xmi
        break; // see isAvailable()
    }
}

void Application::discardAndRun(Command command) {
    if (command == Command::Quit)
        quit_ = true;
    else
        openProject(Project::create());
}

void Application::applySettings() {
    const Settings& wanted = context_.settings;
    if (applied_ == wanted)
        return;
    applyTheme(wanted);
    // A language that no longer exists counts as "follow the system".
    if (wanted.language.empty() || !translator().setLanguage(wanted.language))
        translator().setLanguage(context_.systemLanguage);
    applied_ = wanted;
}

void Application::drawFrame() {
    applySettings();
    // Undo, redo or loading may have removed the active diagram.
    if (!context_.project.find(context_.selection.diagram)) {
        const auto& diagrams = context_.project.diagrams();
        context_.selection.diagram = diagrams.empty() ? DiagramId{} : diagrams.begin()->first;
        context_.selection.views.clear();
    }
    // TODO(E): when stack.revision() has changed and a short delay has passed:
    // context_.diagnostics = validate(project, rules, settings.rules).

    drawMenu();
    if (const auto command = pressedShortcut(context_))
        run(*command);
    drawPanels();
    drawSettingsWindow(context_, settingsOpen_);
    drawUnsavedDialog();
    drawPropertiesDialog(context_);
}

void Application::drawPanels() {
    const ImGuiID dockspace = ImGui::GetID("main");
    // No saved layout yet, or the user asked for the default one.
    if (resetLayout_ || !ImGui::DockBuilderGetNode(dockspace)) {
        buildDefaultLayout(dockspace, ImGui::GetMainViewport()->WorkSize);
        if (resetLayout_)
            for (auto& panel : panels_)
                panel->visible = true;
        resetLayout_ = false;
    }
    ImGui::DockSpaceOverViewport(dockspace, ImGui::GetMainViewport());

    // At the start every panel appears at once; the last one must not take the
    // focus and with it the front tab that was saved.
    const ImGuiWindowFlags flags = ImGui::GetFrameCount() <= 2 ? ImGuiWindowFlags_NoFocusOnAppearing : 0;
    for (auto& panel : panels_) {
        if (panel->visible) {
            if (ImGui::Begin(windowName(panel->id()).c_str(), &panel->visible, flags))
                panel->draw(context_);
            ImGui::End();
        }
        if (panel->visible)
            context_.settings.hiddenPanels.erase(panel->id());
        else
            context_.settings.hiddenPanels.insert(panel->id());
    }
}

void Application::drawMenu() {
    if (!ImGui::BeginMainMenuBar())
        return;
    const auto item = [&](Command command) {
        if (commandMenuItem(context_, command))
            run(command);
    };
    if (ImGui::BeginMenu(tr("app.menu.file"))) {
        item(Command::NewProject);
        item(Command::Open);
        ImGui::Separator();
        item(Command::Save);
        item(Command::SaveAs);
        ImGui::Separator();
        item(Command::ImportXmi);
        item(Command::ExportXmi);
        ImGui::Separator();
        item(Command::Settings);
        ImGui::Separator();
        item(Command::Quit);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.edit"))) {
        item(Command::Undo);
        item(Command::Redo);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.view"))) {
        for (auto& panel : panels_)
            ImGui::MenuItem(windowName(panel->id()).c_str(), nullptr, &panel->visible);
        ImGui::Separator();
        resetLayout_ |= ImGui::MenuItem(tr("app.menu.view.reset_layout"));
        if (ImGui::BeginMenu(tr("app.menu.view.theme"))) {
            ThemeId& theme = context_.settings.theme;
            if (ImGui::MenuItem(tr("app.theme.dark"), nullptr, theme == ThemeId::Dark))
                theme = ThemeId::Dark;
            if (ImGui::MenuItem(tr("app.theme.light"), nullptr, theme == ThemeId::Light))
                theme = ThemeId::Light;
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.language"))) {
        const Translator& t = translator();
        for (const std::string& code : t.languages())
            // Each language under its own name, so that everyone finds theirs.
            if (ImGui::MenuItem(t.textIn(code, "language.name"), nullptr, code == t.language()))
                context_.settings.language = code;
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void Application::drawUnsavedDialog() {
    const std::string title = std::string(tr("app.unsaved.title")) + "###unsaved";
    if (waiting_ && !ImGui::IsPopupOpen(title.c_str()))
        ImGui::OpenPopup(title.c_str());
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    ImGui::TextUnformatted(tr("app.unsaved.question", {{"project", projectName(context_)}}).c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();

    std::optional<Command> confirmed;
    bool close = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    // TODO(A): save first, then discardAndRun(*waiting_).
    ImGui::BeginDisabled(!isAvailable(context_, Command::Save));
    accentButton(context_.settings, tr("app.unsaved.save"));
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("app.unsaved.discard")))
        confirmed = waiting_;
    ImGui::SameLine();
    close |= ImGui::Button(tr("app.unsaved.cancel"));
    if (confirmed || close) {
        waiting_.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    if (confirmed)
        discardAndRun(*confirmed);
}

} // namespace kuml
