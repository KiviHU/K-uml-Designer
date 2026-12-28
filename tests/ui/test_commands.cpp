#include "ui/panels/commands.h"

#include "headless.h"

#include <doctest/doctest.h>

#include <optional>
#include <string>

using namespace kuml;

namespace {

struct Fixture {
    test::Headless ui;
    AppContext context;
    std::string text;
    bool withField = false;
    bool withPopup = false;

    std::optional<Command> frame() {
        std::optional<Command> result;
        ui.frame([&] {
            if (withField) {
                ImGui::SetKeyboardFocusHere();
                ImGui::InputText("##field", text.data(), text.capacity());
            }
            if (withPopup) {
                ImGui::OpenPopup("popup");
                if (ImGui::BeginPopupModal("popup"))
                    ImGui::EndPopup();
            }
            result = pressedShortcut(context);
        });
        return result;
    }

    std::optional<Command> press(ImGuiKeyChord chord) {
        frame();
        frame(); // routes and focus settle
        ui.keys(chord, true);
        std::optional<Command> result;
        for (int i = 0; i < 3; ++i) // the event queue may spread the keys over several frames
            if (const auto command = frame())
                result = command;
        ui.keys(chord, false);
        for (int i = 0; i < 3; ++i)
            frame();
        return result;
    }

    void change(const char* name) {
        Transaction tx(context.project);
        tx.create(ElementKind::Class, context.project.root(), name);
        tx.commit(context.stack, "edit.create");
    }
};

constexpr ImGuiKeyChord kCtrl = ImGuiMod_Ctrl;
constexpr ImGuiKeyChord kCtrlShift = ImGuiMod_Ctrl | ImGuiMod_Shift;

} // namespace

TEST_CASE("shortcuts report their command only when it is available") {
    Fixture f;
    CHECK(f.press(kCtrl | ImGuiKey_N) == Command::NewProject);
    CHECK(f.press(kCtrl | ImGuiKey_Z) == std::nullopt); // nothing to undo
    f.change("A");
    CHECK(f.press(kCtrl | ImGuiKey_Z) == Command::Undo);
    CHECK(f.press(kCtrl | ImGuiKey_Y) == std::nullopt);
    f.context.stack.undo(f.context.project);
    CHECK(f.press(kCtrl | ImGuiKey_Y) == Command::Redo);
    CHECK(f.press(kCtrlShift | ImGuiKey_Z) == Command::Redo);
    CHECK(f.press(ImGuiKey_Z) == std::nullopt);
    CHECK(f.press(kCtrl | ImGuiKey_S) == Command::Save);
    CHECK(f.press(kCtrlShift | ImGuiKey_S) == Command::SaveAs);
    CHECK(f.press(kCtrl | ImGuiKey_O) == Command::Open);
    CHECK(f.press(ImGuiKey_Delete) == std::nullopt); // nothing is selected
}

TEST_CASE("shortcuts are silent while a text field is edited or a popup is open") {
    Fixture f;
    f.change("A");
    f.text.reserve(64);
    SUBCASE("text field") { f.withField = true; }
    SUBCASE("popup") { f.withPopup = true; }
    CHECK(f.press(kCtrl | ImGuiKey_Z) == std::nullopt);
    CHECK(f.press(kCtrl | ImGuiKey_N) == std::nullopt);
}

TEST_CASE("the menu shows the shortcuts with translated key names") {
    const test::Headless ui;
    CHECK(shortcutText(Command::SaveAs) == "Ctrl+Shift+S");
    CHECK(shortcutText(Command::Undo) == "Ctrl+Z");
    CHECK(shortcutText(Command::Redo) == "Ctrl+Y");
    CHECK(shortcutText(Command::Quit).empty());
    CHECK(shortcutText(Command::RemoveView) == "Shift+Delete");
    translator().setLanguage("de");
    CHECK(shortcutText(Command::SaveAs) == "Strg+Umschalt+S");
    CHECK(shortcutText(Command::Delete) == "Entf");
}

TEST_CASE("the window title shows the project and unsaved changes") {
    Fixture f;
    CHECK(windowTitle(f.context) == "Untitled – K-uml Designer");
    f.change("A");
    CHECK(windowTitle(f.context) == "Untitled* – K-uml Designer");
    f.context.projectFile = std::filesystem::path(u8"folder/Bőség.v2.kuml");
    CHECK(windowTitle(f.context) == "Bőség.v2* – K-uml Designer");
    f.context.stack.markSaved();
    CHECK(windowTitle(f.context) == "Bőség.v2 – K-uml Designer");
}
