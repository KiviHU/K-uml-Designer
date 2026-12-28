#pragma once

#include "i18n/translator.h"
#include "ui/app_context.h"
#include "ui/theme/theme.h"

#include <imgui.h>

#include <filesystem>
#include <functional>

namespace kuml::test {

// ImGui without a window: draws into memory and takes simulated input.
class Headless {
public:
    Headless() {
        translator().load(std::filesystem::path(KUML_ASSETS_DIR) / "lang");
        translator().setLanguage("en");
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = kSize;
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        loadFonts(std::filesystem::path(KUML_ASSETS_DIR) / "fonts");
        applyTheme({});
    }
    ~Headless() {
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            texture->SetStatus(ImTextureStatus_Destroyed);
        ImGui::DestroyContext();
    }
    Headless(const Headless&) = delete;
    Headless& operator=(const Headless&) = delete;

    // One frame; `content` is drawn in a window that fills the display.
    void frame(const std::function<void()>& content) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(kSize);
        ImGui::Begin("test", nullptr, ImGuiWindowFlags_NoDecoration);
        content();
        ImGui::End();
        ImGui::Render();
        // What a renderer does: accept every texture request.
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
            texture->SetTexID(1);
            texture->SetStatus(ImTextureStatus_OK);
        }
    }

    void click(ImVec2 at, const std::function<void()>& content) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(at.x, at.y);
        frame(content);
        io.AddMouseButtonEvent(0, true);
        frame(content);
        io.AddMouseButtonEvent(0, false);
        frame(content);
        ImGui::GetIO().DeltaTime = 1.0f; // the next click is not a double click
        frame(content);
        ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    }

    // Clicks down a column until `done`; false if that never happens.
    bool clickUntil(float x, const std::function<void()>& content, const std::function<bool()>& done) {
        for (float y = 4; y < kSize.y; y += 9) {
            click({x, y}, content);
            if (done())
                return true;
        }
        return false;
    }

    void keys(ImGuiKeyChord chord, bool down) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, down && (chord & ImGuiMod_Ctrl));
        io.AddKeyEvent(ImGuiMod_Shift, down && (chord & ImGuiMod_Shift));
        io.AddKeyEvent(static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_), down);
    }

    static constexpr ImVec2 kSize{600, 900};
};

} // namespace kuml::test
