#include "app/application.h"

#include "app/dock_layout.h"
#include "diagrams/common/registry.h"
#include "i18n/translator.h"
#include "ui/dialogs/properties_dialog.h"
#include "ui/theme/theme.h"

#include <imgui.h>
#include <imgui_internal.h>

namespace kuml {

Application::Application() : panels_(createPanels()) {
    context_.diagramTypes = createDiagramTypes();
    context_.rules = RuleRegistry::createDefault();
}

void Application::drawFrame() {
    drawMenu();

    const ImGuiID dockspace = ImGui::GetID("main");
    // No saved layout yet, or the user asked for the default one.
    if (resetLayout_ || !ImGui::DockBuilderGetNode(dockspace)) {
        buildDefaultLayout(dockspace, ImGui::GetMainViewport()->WorkSize);
        for (auto& panel : panels_)
            panel->visible = true;
        resetLayout_ = false;
    }
    ImGui::DockSpaceOverViewport(dockspace, ImGui::GetMainViewport());

    for (auto& panel : panels_) {
        if (!panel->visible)
            continue;
        if (ImGui::Begin(windowName(panel->id()).c_str(), &panel->visible))
            panel->draw(context_);
        ImGui::End();
    }
    drawPropertiesDialog(context_);
}

void Application::drawMenu() {
    if (!ImGui::BeginMainMenuBar())
        return;
    if (ImGui::BeginMenu(tr("app.menu.file"))) {
        quit_ |= ImGui::MenuItem(tr("app.menu.file.quit"));
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.edit"))) {
        if (ImGui::MenuItem(tr("app.menu.edit.undo"), "Ctrl+Z", false, context_.stack.canUndo()))
            context_.stack.undo(context_.project);
        if (ImGui::MenuItem(tr("app.menu.edit.redo"), "Ctrl+Y", false, context_.stack.canRedo()))
            context_.stack.redo(context_.project);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.view"))) {
        for (auto& panel : panels_)
            ImGui::MenuItem(windowName(panel->id()).c_str(), nullptr, &panel->visible);
        ImGui::Separator();
        resetLayout_ |= ImGui::MenuItem(tr("app.menu.view.reset_layout"));
        if (ImGui::BeginMenu(tr("app.menu.view.theme"))) {
            ThemeId& theme = context_.settings.theme;
            for (const auto& [id, key] : {std::pair{ThemeId::Dark, "app.theme.dark"},
                                          std::pair{ThemeId::Light, "app.theme.light"}}) {
                if (ImGui::MenuItem(tr(key), nullptr, theme == id)) {
                    theme = id;
                    applyTheme(context_.settings);
                }
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.language"))) {
        Translator& t = translator();
        for (const std::string& code : t.languages()) {
            // Each language under its own name, so that everyone finds theirs.
            if (ImGui::MenuItem(t.textIn(code, "language.name"), nullptr, code == t.language())) {
                t.setLanguage(code);
                context_.settings.language = code;
            }
        }
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

} // namespace kuml
