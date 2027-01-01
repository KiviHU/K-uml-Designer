#include "app/setup/wizard.h"

#include "i18n/translator.h"
#include "ui/theme/theme.h"
#include "ui/theme/widgets.h"

#include <misc/cpp/imgui_stdlib.h>

#include <exception>
#include <utility>

namespace kuml::setup {

namespace {

void text(const std::string& s) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(s.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
}

void heading(const char* s) {
    ImGui::PushFont(fontFor(FontStyle::Bold), ImGui::GetStyle().FontSizeBase * 1.4f);
    text(s);
    ImGui::PopFont();
    ImGui::Spacing();
}

} // namespace

Wizard::Wizard(Task task, std::filesystem::path source, Home home, ImTextureID logo)
    : task_(task), source_(std::move(source)), home_(std::move(home)), logo_(logo),
      folder_((task == Task::Install ? defaultFolder(home_) : source_).string()) {
    applyTheme(settings_);
}

std::string Wizard::title() const {
    return tr(task_ == Task::Install ? "setup.title" : "setup.remove.title");
}

void Wizard::requestQuit() {
    if (page_ != Page::Progress && !dialog_.isOpen())
        quit_ = true;
}

void Wizard::start() {
    error_.clear();
    try {
        if (task_ == Task::Uninstall) {
            uninstall(source_, home_);
            page_ = Page::Done;
            return;
        }
        installation_.emplace(source_, std::filesystem::path(folder_).lexically_normal(), home_, integrate_);
        page_ = Page::Progress;
    } catch (const std::exception& e) {
        error_ = e.what();
    }
}

void Wizard::advance() {
    try {
        if (!installation_->step())
            page_ = Page::Done;
    } catch (const std::exception& e) {
        error_ = e.what();
        installation_->undo();
        page_ = Page::Folder;
    }
}

void Wizard::drawFrame() {
    if (page_ == Page::Progress)
        advance();
    if (const auto result = dialog_.poll()) {
        if (result->file)
            folder_ = folderInside(*result->file).string();
        else
            error_ = result->error; // empty if it was only cancelled
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::SetNextWindowViewport(viewport->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin("###setup", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    const float unit = ImGui::GetFontSize();
    drawSide(unit * 10.0f);
    ImGui::SetCursorPos({unit * 11.5f, unit * 1.5f});
    ImGui::BeginGroup();
    const ImVec2 space = ImGui::GetContentRegionAvail();
    const float buttons = ImGui::GetFrameHeight() + unit * 1.5f;
    if (ImGui::BeginChild("page", {space.x - unit * 1.5f, space.y - buttons}))
        drawPage();
    ImGui::EndChild();
    drawButtons();
    ImGui::EndGroup();
    ImGui::End();
}

void Wizard::drawSide(float width) {
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetWindowPos();
    const float unit = ImGui::GetFontSize();
    const AccentShades shades = accentShades(settings_);
    list.AddRectFilled(at, {at.x + width, at.y + ImGui::GetWindowHeight()}, ImGui::GetColorU32(toImGui(shades.base)));
    if (logo_ == ImTextureID_Invalid)
        return;
    const float size = unit * 5.0f;
    const ImVec2 corner{at.x + (width - size) * 0.5f, at.y + unit * 2.0f};
    list.AddRectFilled({corner.x - unit, corner.y - unit}, {corner.x + size + unit, corner.y + size + unit},
                       ImGui::GetColorU32(ImGuiCol_WindowBg), unit * 0.5f);
    list.AddImage(logo_, corner, {corner.x + size, corner.y + size});
}

void Wizard::drawFolder() {
    heading(tr("setup.folder.title"));
    text(tr("setup.folder.text"));
    const char* browse = tr("setup.folder.browse");
    const ImGuiStyle& style = ImGui::GetStyle();
    const float button = ImGui::CalcTextSize(browse).x + style.FramePadding.x * 2.0f;
    ImGui::BeginDisabled(dialog_.isOpen());
    ImGui::SetNextItemWidth(-button - style.ItemSpacing.x);
    ImGui::InputText("###folder", &folder_);
    ImGui::SameLine();
    if (ImGui::Button(browse)) {
        error_.clear();
        dialog_.open({FileDialog::Mode::Folder, {}, {}, home_.folder.string(), {}});
    }
    ImGui::EndDisabled();
    ImGui::Spacing();
    ImGui::Checkbox(tr("setup.folder.integrate"), &integrate_);
    ImGui::Spacing();
    if (isInstalled(folder_))
        text(tr("setup.folder.update"));
}

void Wizard::drawPage() {
    const bool install = task_ == Task::Install;
    switch (page_) {
    case Page::Welcome: {
        heading(tr(install ? "setup.welcome.title" : "setup.remove.title"));
        text(install ? std::string(tr("setup.welcome.text")) : tr("setup.remove.text", {{"folder", folder_}}));
        const Translator& t = translator();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        if (ImGui::BeginCombo(tr("app.menu.language"), t.textIn(t.language(), "language.name"))) {
            for (const std::string& code : t.languages())
                if (ImGui::Selectable(t.textIn(code, "language.name"), code == t.language()))
                    translator().setLanguage(code);
            ImGui::EndCombo();
        }
        break;
    }
    case Page::Folder: drawFolder(); break;
    case Page::Progress:
        heading(tr("setup.progress.title"));
        ImGui::ProgressBar(installation_ ? installation_->progress() : 0.0f);
        break;
    case Page::Done:
        heading(tr(install ? "setup.done.title" : "setup.remove.done"));
        text(tr(install ? "setup.done.text" : "setup.remove.kept"));
        if (install)
            ImGui::Checkbox(tr("setup.done.launch"), &launch_);
        break;
    }
    if (!error_.empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, toImGui(severityColor(settings_.theme, Severity::Error)));
        text(tr("setup.error"));
        ImGui::PopStyleColor();
        text(error_);
    }
}

void Wizard::drawButtons() {
    const bool install = task_ == Task::Install;
    const float unit = ImGui::GetFontSize();
    const ImVec2 size{unit * 7.5f, 0.0f};
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - unit * 1.5f - size.x * 3.0f - gap * 2.0f);

    ImGui::BeginDisabled(page_ != Page::Folder || dialog_.isOpen());
    if (ImGui::Button(tr("setup.back"), size)) {
        error_.clear();
        page_ = Page::Welcome;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();

    const bool last = page_ == Page::Done;
    const bool acts = !last && (page_ == Page::Folder || !install);
    const char* label = tr(last                     ? "setup.finish"
                           : !install               ? "setup.remove.action"
                           : page_ == Page::Welcome ? "setup.next"
                                                    : "setup.install");
    const bool ready = page_ != Page::Progress && !dialog_.isOpen() && !(acts && folder_.empty());
    ImGui::BeginDisabled(!ready);
    const bool next = accentButton(settings_, (std::string(label) + "###next").c_str(), size);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(last || page_ == Page::Progress || dialog_.isOpen());
    if (ImGui::Button(tr("app.unsaved.cancel"), size))
        quit_ = true;
    ImGui::EndDisabled();

    if (!next)
        return;
    if (last) {
        if (install && launch_)
            startDetached(programIn(std::filesystem::path(folder_).lexically_normal()));
        quit_ = true;
    } else if (acts) {
        start();
    } else {
        page_ = Page::Folder;
    }
}

} // namespace kuml::setup
