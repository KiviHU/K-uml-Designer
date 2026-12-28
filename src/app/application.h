#pragma once

#include "ui/app_context.h"
#include "ui/panels/commands.h"
#include "ui/panels/panel.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace kuml {

// The user interface of one frame; knows nothing about SDL or OpenGL.
class Application {
public:
    // Needs an ImGui context and loaded languages. `systemLanguage` is used
    // while the settings name none.
    Application(Settings settings, std::string systemLanguage);

    AppContext& context() { return context_; }
    void drawFrame();

    // Shows another project without asking about unsaved changes.
    void openProject(Project project, std::filesystem::path file = {});
    void run(Command command);

    // The user wants to close the main window; asks if there are unsaved changes.
    void requestQuit() { run(Command::Quit); }
    bool wantsQuit() const { return quit_; }

private:
    void applySettings();
    void drawMenu();
    void drawPanels();
    void drawUnsavedDialog();
    void discardAndRun(Command command);

    AppContext context_;
    std::vector<std::unique_ptr<Panel>> panels_;
    std::optional<Settings> applied_; // what ImGui and the translator currently show
    std::optional<Command> waiting_;  // NewProject or Quit, until the user has answered
    bool settingsOpen_ = false;
    bool resetLayout_ = false;
    bool quit_ = false;
};

} // namespace kuml
