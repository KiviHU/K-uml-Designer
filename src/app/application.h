#pragma once

#include "app/file_dialog.h"
#include "ui/app_context.h"
#include "ui/autosave.h"
#include "ui/panels/commands.h"
#include "ui/panels/panel.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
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

    void run(Command command);

    // Turns automatic saving on; `folder` is for projects that were never saved.
    void setAutosaveFolder(std::filesystem::path folder) { autosave_.setFolder(std::move(folder)); }
    // What the program starts with: a .kuml or XMI file. Both ask whether to
    // restore what an unexpected end has left behind.
    void openFile(const std::filesystem::path& file);
    void offerRecovery();

    // The user wants to close the main window; asks if there are unsaved changes.
    void requestQuit();
    bool wantsQuit() const { return quit_; }

private:
    void applySettings();
    void drawMenu();
    void drawPanels();
    void drawUnsavedDialog();
    void drawRecoveryDialog();
    void drawFileDialog();
    void drawError();
    void drawReport();
    void discardAndRun(Command command);
    void askForFile(Command purpose); // Open, SaveAs, ImportXmi, ExportXmi or Insert
    void fileChosen(const FileDialog::Result& result);
    void saved(bool success);
    void validateAfterChanges();

    AppContext context_;
    std::vector<std::unique_ptr<Panel>> panels_;
    std::optional<Settings> applied_; // what ImGui and the translator currently show
    std::optional<Command> waiting_;  // a command that replaces the project, until the user has answered
    std::optional<Command> afterSave_; // the same, once the user chose to save first
    FileDialog fileDialog_;
    Autosave autosave_;
    std::optional<Autosave::Offer> recovery_; // until the user has answered
    Command filePurpose_ = Command::Open;

    using Validated = std::pair<std::size_t, RuleSettings>; // revision and severities
    std::optional<Validated> validated_;
    std::optional<Validated> latest_;
    double latestSince_ = 0.0;
    bool settingsOpen_ = false;
    bool resetLayout_ = false;
    bool quit_ = false;
};

} // namespace kuml
