#include "app/application.h"

#include "app/dock_layout.h"
#include "diagrams/common/registry.h"
#include "i18n/translator.h"
#include "ui/dialogs/insert_dialog.h"
#include "ui/dialogs/properties_dialog.h"
#include "ui/document.h"
#include "ui/panels/edit_actions.h"
#include "ui/panels/navigation.h"
#include "ui/settings/settings_window.h"
#include "ui/theme/widgets.h"

#include <imgui.h>
#include <imgui_internal.h> // DockBuilder

#include <set>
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

void Application::requestQuit() {
    if (!fileDialog_.isOpen()) // it would stay behind
        run(Command::Quit);
}

void Application::run(Command command) {
    if (runEditCommand(context_, command))
        return;
    switch (command) {
    case Command::NewProject:
    case Command::Open:
    case Command::ImportXmi:
    case Command::Quit:
        if (context_.stack.isModified())
            waiting_ = command;
        else
            discardAndRun(command);
        break;
    case Command::Save:
        if (context_.projectFile.empty())
            askForFile(Command::SaveAs);
        else
            saved(saveDocument(context_, context_.projectFile));
        break;
    case Command::SaveAs: askForFile(Command::SaveAs); break;
    case Command::Settings: settingsOpen_ = true; break;
    case Command::ExportXmi: case Command::Insert: askForFile(command); break;
    default: break; // done by runEditCommand()
    }
}

void Application::discardAndRun(Command command) {
    if (command == Command::Open || command == Command::ImportXmi) {
        askForFile(command);
        return;
    }
    autosave_.forget();
    if (command == Command::Quit)
        quit_ = true;
    else
        setProject(context_, Project::create());
}

void Application::openFile(const std::filesystem::path& file) {
    if (isXmiFile(file)) {
        if (importDocument(context_, file))
            autosave_.forget();
    } else if (openDocument(context_, file)) {
        autosave_.forget();
        recovery_ = autosave_.offerFor(file);
    }
}

void Application::offerRecovery() { recovery_ = autosave_.offerUntitled(); }

void Application::askForFile(Command purpose) {
    if (fileDialog_.isOpen())
        return;
    filePurpose_ = purpose;
    const bool xmi = purpose == Command::ImportXmi || purpose == Command::ExportXmi;
    const bool any = purpose == Command::Insert;
    const bool open = any || purpose == Command::Open || purpose == Command::ImportXmi;
    const std::u8string folder = context_.projectFile.parent_path().u8string();
    fileDialog_.open({open ? FileDialog::Mode::Open : FileDialog::Mode::Save,
                      tr(any   ? "app.file_type.any"
                         : xmi ? "app.file_type.xmi"
                               : "app.file_type"),
                      any ? "kuml,xmi,uml,xml" : !xmi ? "kuml" : open ? "xmi,uml,xml" : "xmi",
                      {folder.begin(), folder.end()},
                      projectName(context_) + (xmi ? ".xmi" : ".kuml")});
}

void Application::fileChosen(const FileDialog::Result& result) {
    if (!result.error.empty()) {
        context_.error = tr("app.error.dialog");
        context_.errorDetail = result.error;
    }
    if (!result.file) {
        saved(false);
        return;
    }
    if (filePurpose_ == Command::Open || filePurpose_ == Command::ImportXmi) {
        openFile(*result.file);
        return;
    }
    if (filePurpose_ == Command::Insert) {
        readForInsertion(context_, *result.file);
        return;
    }
    const bool xmi = filePurpose_ == Command::ExportXmi;
    const std::filesystem::path file = xmi ? withXmiExtension(*result.file) : withKumlExtension(*result.file);
    std::error_code ignored;
    // The dialog asked about replacing the name the user typed, not this one.
    if (file != *result.file && file != context_.projectFile && std::filesystem::exists(file, ignored)) {
        const std::u8string name = file.filename().u8string();
        context_.error = tr("app.error.exists", {{"file", std::string(name.begin(), name.end())}});
        saved(false);
        return;
    }
    if (xmi)
        exportDocument(context_, file);
    else
        saved(saveDocument(context_, file));
}

void Application::saved(bool success) {
    const auto next = std::exchange(afterSave_, std::nullopt);
    if (success)
        autosave_.forget();
    if (success && next)
        discardAndRun(*next);
}

// Shortly after the last change, so that a drag is not slowed down.
void Application::validateAfterChanges() {
    constexpr double kPause = 0.3; // seconds
    Validated now{context_.stack.revision(), context_.settings.rules};
    if (now != latest_) {
        latest_ = now;
        latestSince_ = ImGui::GetTime();
    }
    if (!context_.validateNow && (now == validated_ || ImGui::GetTime() - latestSince_ < kPause))
        return;
    context_.diagnostics = validate(context_.project, context_.rules, context_.settings.rules);
    context_.validateNow = false;
    validated_ = std::move(now);
}

void Application::applySettings() {
    const Settings& wanted = context_.settings;
    if (applied_ == wanted)
        return;
    applyTheme(wanted);
    std::set<std::string> relaxed;
    for (const auto& [id, severity] : wanted.rules)
        if (severity != Severity::Error)
            relaxed.insert(id);
    context_.diagramTypes.setRelaxedRules(relaxed);
    // A language that no longer exists counts as "follow the system".
    if (wanted.language.empty() || !translator().setLanguage(wanted.language))
        translator().setLanguage(context_.systemLanguage);
    applied_ = wanted;
}

void Application::drawFrame() {
    applySettings();
    // Undo, redo or loading may have removed the active diagram.
    if (context_.selection.diagram && !context_.project.find(context_.selection.diagram)) {
        const auto& diagrams = context_.project.diagrams();
        context_.selection.diagram = diagrams.empty() ? DiagramId{} : diagrams.begin()->first;
        context_.selection.views.clear();
    }
    validateAfterChanges();
    if (!ImGui::IsAnyItemActive()) // not in the middle of a drag
        autosave_.update(context_, ImGui::GetTime());

    drawMenu();
    if (const auto command = pressedShortcut(context_))
        run(*command);
    drawPanels();
    drawSettingsWindow(context_, settingsOpen_);
    drawUnsavedDialog();
    drawRecoveryDialog();
    if (!waiting_)
        drawInsertDialog(context_);
    drawFileDialog();
    drawError();
    drawReport();
    drawPropertiesDialog(context_);
    drawDeletionDialog(context_); // also when every panel is hidden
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
        item(Command::Insert);
        ImGui::Separator();
        item(Command::Settings);
        ImGui::Separator();
        item(Command::Quit);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.edit"))) {
        item(Command::Undo);
        item(Command::Redo);
        ImGui::Separator();
        item(Command::Delete);
        item(Command::RemoveView);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.diagram"))) {
        if (ImGui::BeginMenu(tr("app.menu.diagram.new"))) {
            if (const auto kind = diagramKindMenu())
                createDiagram(context_, *kind, context_.selection.element);
            ImGui::EndMenu();
        }
        ImGui::Separator();
        item(Command::FitToContent);
        item(Command::Arrange);
        item(Command::ZoomToFit);
        ImGui::Separator();
        item(Command::Validate);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("app.menu.view"))) {
        item(Command::Back);
        item(Command::Forward);
        ImGui::Separator();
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
    // A message is read first: two windows that each open themselves would close
    // one another at every frame.
    const bool message = !context_.error.empty() || !context_.report.summary.empty();
    if (waiting_ && !message && !ImGui::IsPopupOpen(title.c_str()))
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
    const bool save = accentButton(context_.settings, tr("app.unsaved.save"));
    ImGui::SameLine();
    if (ImGui::Button(tr("app.unsaved.discard")))
        confirmed = waiting_;
    ImGui::SameLine();
    close |= ImGui::Button(tr("app.unsaved.cancel"));
    if (save)
        afterSave_ = waiting_;
    if (confirmed || save || close) {
        waiting_.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    if (confirmed)
        discardAndRun(*confirmed);
    if (save)
        run(Command::Save);
}

void Application::drawRecoveryDialog() {
    const std::string title = std::string(tr("app.recovery.title")) + "###recovery";
    const bool others = waiting_ || !context_.error.empty() || !context_.report.summary.empty();
    if (recovery_ && !others && !ImGui::IsPopupOpen(title.c_str()))
        ImGui::OpenPopup(title.c_str());
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    ImGui::TextUnformatted(tr(recovery_ && recovery_->project.empty() ? "app.recovery.untitled" : "app.recovery.project",
                              {{"project", projectName(context_)}}).c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    // No third answer: the next automatic save would replace the file anyway.
    const bool restore = accentButton(context_.settings, tr("app.recovery.restore"));
    ImGui::SameLine();
    const bool discard = ImGui::Button(tr("app.recovery.discard"));
    if (restore || discard || !recovery_)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (!recovery_ || (!restore && !discard))
        return;
    const Autosave::Offer offer = *std::exchange(recovery_, std::nullopt);
    if (restore)
        autosave_.restore(context_, offer);
    else
        autosave_.discard(offer);
}

// Keeps the project unchanged while the dialog of the system is open.
void Application::drawFileDialog() {
    const std::string title = std::string(tr("app.title")) + "###file_dialog";
    if (fileDialog_.isOpen() && !ImGui::IsPopupOpen(title.c_str()))
        ImGui::OpenPopup(title.c_str());
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::TextUnformatted(tr("app.file_dialog.waiting"));
    const std::optional<FileDialog::Result> result = fileDialog_.poll();
    if (!fileDialog_.isOpen())
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (result)
        fileChosen(*result);
}

void Application::drawError() {
    const std::string title = std::string(tr("app.error.title")) + "###error";
    if (!context_.error.empty() && !ImGui::IsPopupOpen(title.c_str()))
        ImGui::OpenPopup(title.c_str());
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    ImGui::TextUnformatted(context_.error.c_str());
    if (!context_.errorDetail.empty())
        ImGui::TextDisabled("%s", context_.errorDetail.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (accentButton(context_.settings, tr("app.error.close")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        context_.error.clear();
        context_.errorDetail.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Damaged files can give hundreds of lines, so the list scrolls.
void Application::drawReport() {
    AppContext::Report& report = context_.report;
    const std::string title = std::string(tr("app.report.title")) + "###report";
    if (!report.summary.empty() && !ImGui::IsPopupOpen(title.c_str()))
        ImGui::OpenPopup(title.c_str());
    const float unit = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({unit * 44.0f, unit * 24.0f}, ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::TextWrapped("%s", report.summary.c_str());
    ImGui::Spacing();
    if (ImGui::BeginChild("lines", {0, -ImGui::GetFrameHeightWithSpacing()}, ImGuiChildFlags_Borders))
        for (const std::string& line : report.lines) {
            ImGui::Bullet();
            ImGui::TextWrapped("%s", line.c_str());
        }
    ImGui::EndChild();
    if (accentButton(context_.settings, tr("app.error.close")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        report = {};
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace kuml
