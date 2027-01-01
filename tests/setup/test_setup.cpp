// The installer for Linux, in temporary folders only.

#include "app/setup/installation.h"
#include "app/setup/wizard.h"
#include "io/files.h"

#include "../ui/headless.h"

#include <doctest/doctest.h>
#include <imgui_internal.h> // HoveredId

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace kuml;
namespace fs = std::filesystem;

namespace {

struct Place {
    fs::path root = fs::temp_directory_path() / ("kuml-test-setup ő$%-" + std::to_string(std::random_device{}()));
    fs::path payload = root / "payload";
    setup::Home home{root / "home", root / "home/.local/share"};
    fs::path folder = setup::defaultFolder(home);

    Place() {
        fs::create_directories(home.folder);
        put("bin/k-uml-designer", "program 1");
        fs::permissions(payload / "bin/k-uml-designer", fs::perms::owner_exec, fs::perm_options::add);
        put("share/k-uml-designer/assets/lang/a.json", "{}");
        put("share/k-uml-designer/assets/old/only.txt", "old");
        put("share/applications/k-uml-designer.desktop",
            "[Desktop Entry]\nName=K-uml Designer\nExec=k-uml-designer %f\nIcon=k-uml-designer\n");
        put("share/mime/packages/k-uml-designer.xml", "<mime-info/>");
        put("share/icons/hicolor/16x16/apps/k-uml-designer.png", "icon");
    }
    ~Place() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
    Place(const Place&) = delete;
    Place& operator=(const Place&) = delete;

    void put(const std::string& file, const std::string& text) const {
        fs::create_directories((payload / file).parent_path());
        std::ofstream(payload / file) << text;
    }
    void install() const { setup::Installation(payload, folder, home, true).run(); }
    std::size_t filesAt(const fs::path& where) const {
        std::size_t count = 0;
        if (fs::exists(where))
            for (const auto& entry : fs::recursive_directory_iterator(where))
                count += entry.is_regular_file() ? 1 : 0;
        return count;
    }
    fs::path entry() const { return home.data / "applications/k-uml-designer.desktop"; }
};

} // namespace

TEST_CASE("the program is installed, updated and removed without a trace") {
    const Place p;
    CHECK(p.folder == p.home.folder / "K-uml-Designer");
    p.install();
    CHECK(setup::isInstalled(p.folder));
    CHECK(readFile(p.folder / "bin/k-uml-designer") == "program 1");
    CHECK((fs::status(p.folder / "bin/k-uml-designer").permissions() & fs::perms::owner_exec) != fs::perms::none);
    CHECK(fs::exists(p.home.data / "icons/hicolor/16x16/apps/k-uml-designer.png"));
    CHECK(fs::exists(p.home.data / "mime/packages/k-uml-designer.xml"));
    CHECK(readFile(p.entry()).find("--uninstall") != std::string::npos);

    // A newer version without one of the files, next to something of the user.
    std::ofstream(p.folder / "my notes.txt") << "mine";
    p.put("bin/k-uml-designer", "program 2");
    fs::remove_all(p.payload / "share/k-uml-designer/assets/old");
    p.install();
    CHECK(readFile(p.folder / "bin/k-uml-designer") == "program 2");
    CHECK_FALSE(fs::exists(p.folder / "share/k-uml-designer/assets/old"));

    setup::uninstall(p.folder, p.home);
    CHECK(readFile(p.folder / "my notes.txt") == "mine");
    CHECK(p.filesAt(p.folder) == 1);
    CHECK_FALSE(fs::exists(p.folder / "bin"));
    CHECK_FALSE(fs::exists(p.entry()));
    CHECK_FALSE(fs::exists(p.home.data / "icons/hicolor/16x16/apps/k-uml-designer.png"));
    CHECK_THROWS(setup::uninstall(p.folder, p.home));

    fs::remove(p.folder / "my notes.txt");
    p.install();
    setup::uninstall(p.folder, p.home);
    CHECK_FALSE(fs::exists(p.folder));
}

TEST_CASE("removing one copy leaves the menu entry of another alone") {
    const Place p;
    p.install();
    const fs::path second = p.root / "second";
    setup::Installation(p.payload, second, p.home, true).run();
    const std::string entry = readFile(p.entry());
    setup::uninstall(p.folder, p.home);
    CHECK(readFile(p.entry()) == entry);
    setup::uninstall(second, p.home);
    CHECK_FALSE(fs::exists(p.entry()));
}

TEST_CASE("a changed list of files cannot delete anything outside") {
    const Place p;
    p.install();
    const fs::path outside = p.home.folder / "important.txt";
    std::ofstream(outside) << "keep";
    fs::create_directory_symlink(p.home.folder, p.folder / "link");
    std::ofstream(p.folder / "share/k-uml-designer/installed-files.txt", std::ios::app)
        << "../important.txt\n" << outside.string() << "\nlink/important.txt\n\n";
    setup::uninstall(p.folder, p.home);
    CHECK(readFile(outside) == "keep");
}

TEST_CASE("a failed installation leaves nothing behind") {
    const Place p;
    fs::create_directories(p.folder);
    std::ofstream(p.folder / "bin") << "a file where a folder has to be";
    setup::Installation installation(p.payload, p.folder, p.home, true);
    CHECK_THROWS(installation.run());
    installation.undo();
    CHECK(p.filesAt(p.folder) == 1);
    CHECK_FALSE(fs::exists(p.entry()));

    CHECK_THROWS(setup::Installation(p.root / "nothing", p.folder, p.home, true));
    CHECK_THROWS(setup::Installation(p.payload, p.payload, p.home, true));
    CHECK_THROWS(setup::Installation(p.payload, "relative", p.home, true));
}

TEST_CASE("the menu entry quotes the path of the program") {
    const std::string text = setup::desktopEntry("[Desktop Entry]\nExec=x %f\nIcon=i\n", "/a b/50%/$x/\"q\"/c\\d");
    CHECK(text.find("Exec=\"/a b/50%%/\\\\$x/\\\\\"q\\\\\"/c\\\\\\\\d/bin/k-uml-designer\" %f\n") != std::string::npos);
    CHECK(text.find("Icon=i\nActions=uninstall;\n") != std::string::npos);
}

TEST_CASE("the chosen folder gets a folder for the program") {
    CHECK(setup::folderInside("/opt") == fs::path("/opt/K-uml-Designer"));
    CHECK(setup::folderInside("/opt/") == fs::path("/opt/K-uml-Designer"));
    CHECK(setup::folderInside("/opt/K-uml-Designer") == fs::path("/opt/K-uml-Designer"));
}

TEST_CASE("the wizard installs and removes with a few clicks") {
    const Place p;
    test::Headless ui;
    std::optional<setup::Wizard> wizard;
    const auto frame = [&] {
        ImGui::NewFrame();
        wizard->drawFrame();
        ImGui::Render();
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
            texture->SetTexID(1);
            texture->SetStatus(ImTextureStatus_OK);
        }
    };
    // The buttons are in the last rows of the window.
    const auto press = [&](const char* name) {
        const ImGuiID id = ImHashStr(name, 0, ImHashStr("###setup"));
        for (float y = test::Headless::kSize.y - 4; y > test::Headless::kSize.y - 90; y -= 8)
            for (float x = 10; x < test::Headless::kSize.x; x += 20) {
                ImGui::GetIO().AddMousePosEvent(x, y);
                frame();
                if (ImGui::GetCurrentContext()->HoveredId != id)
                    continue;
                for (const bool down : {true, false}) {
                    ImGui::GetIO().AddMouseButtonEvent(0, down);
                    frame();
                }
                return;
            }
        FAIL("no button " << name);
    };
    wizard.emplace(setup::Wizard::Task::Install, p.payload, p.home);
    for (const char* language : {"hu", "de", "en"}) {
        translator().setLanguage(language);
        frame();
        CHECK(wizard->title() == tr("setup.title"));
    }
    press("###next");
    press("###next");
    for (int i = 0; i < 20; ++i)
        frame();
    CHECK(setup::isInstalled(p.folder));
    CHECK(fs::exists(p.entry()));
    CHECK_FALSE(wizard->wantsQuit());

    wizard.emplace(setup::Wizard::Task::Uninstall, p.folder, p.home);
    frame();
    press("###next");
    CHECK_FALSE(fs::exists(p.folder));
    press("###next");
    CHECK(wizard->wantsQuit());
}
