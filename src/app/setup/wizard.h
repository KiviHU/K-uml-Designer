#pragma once

#include "app/file_dialog.h"
#include "app/setup/installation.h"
#include "ui/settings/settings.h"

#include <imgui.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace kuml::setup {

// The window that installs the program, or removes it. Draws one ImGui frame at a
// time and knows nothing about SDL.
class Wizard {
public:
    enum class Task : std::uint8_t { Install, Uninstall };
    // `source`: the payload, or the folder to remove.
    Wizard(Task task, std::filesystem::path source, Home home, ImTextureID logo = ImTextureID_Invalid);

    void drawFrame();
    void requestQuit(); // ignored while files are being copied
    bool wantsQuit() const { return quit_; }
    std::string title() const;

private:
    enum class Page : std::uint8_t { Welcome, Folder, Progress, Done };

    void drawSide(float width);
    void drawPage();
    void drawButtons();
    void drawFolder();
    void start();
    void advance();

    Task task_;
    std::filesystem::path source_;
    Home home_;
    ImTextureID logo_;
    Settings settings_;
    Page page_ = Page::Welcome;
    std::string folder_; // UTF-8, as typed
    bool integrate_ = true;
    bool launch_ = true;
    std::optional<Installation> installation_;
    std::string error_; // technical text
    FileDialog dialog_;
    bool quit_ = false;
};

} // namespace kuml::setup
