#include "ui/settings/settings.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>

using namespace kuml;

namespace {

struct TemporaryFolder {
    TemporaryFolder() { std::filesystem::create_directories(path); }
    ~TemporaryFolder() { std::filesystem::remove_all(path); }
    std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("kuml-test-settings-" + std::to_string(std::random_device{}()));
    std::filesystem::path file = path / "settings.json";

    Settings load(const std::string& text) const {
        std::ofstream(file, std::ios::binary) << text;
        return loadSettings(file);
    }
};

} // namespace

TEST_CASE("settings survive saving and loading") {
    const TemporaryFolder folder;
    Settings s;
    s.language = "hu";
    s.theme = ThemeId::Light;
    s.accentDark = {1.0f, 0.0f, 51.0f / 255.0f, 1.0f};
    s.accentLight = {0.0f, 128.0f / 255.0f, 1.0f, 1.0f};
    s.rules = {{"CLS-01", Severity::Off}, {"CLS-09", Severity::Info}, {"SM-09", Severity::Error}, {"X", Severity::Warning}};
    s.hiddenPanels = {"minimap", "problems"};
    saveSettings(s, folder.file);
    CHECK(loadSettings(folder.file) == s);

    saveSettings({}, folder.file); // replaces an existing file
    CHECK(loadSettings(folder.file) == Settings{});
    CHECK(std::distance(std::filesystem::directory_iterator(folder.path), {}) == 1); // no temporary file left
}

TEST_CASE("a missing or broken settings file gives the defaults") {
    const TemporaryFolder folder;
    CHECK(loadSettings(folder.path / "missing.json") == Settings{});
    CHECK(loadSettings(folder.path) == Settings{}); // a folder
    for (const char* text : {"", "{", "null", "[]", "42", "\"text\"", "{\"theme\": \"light\"", "\xff\xfe\x00"})
        CHECK(folder.load(text) == Settings{});
}

TEST_CASE("broken values become defaults one by one") {
    const TemporaryFolder folder;
    const Settings s = folder.load(R"({
        "language": 5, "theme": "light", "accentDark": "#12345", "accentLight": "#gg0000",
        "rules": {"A": "off", "B": "loud", "C": 3, "D": null},
        "hiddenPanels": ["minimap", 7, null], "unknown": {"a": 1}
    })");
    Settings expected;
    expected.theme = ThemeId::Light;
    expected.rules = {{"A", Severity::Off}};
    expected.hiddenPanels = {"minimap"};
    CHECK(s == expected);

    CHECK(folder.load(R"({"theme": "blue", "accentDark": [1, 2, 3], "rules": [], "hiddenPanels": {}})") == Settings{});
    CHECK(folder.load(R"({"accentDark": "#-1-1-1", "accentLight": "#+1 2 3"})") == Settings{});
    CHECK(folder.load(R"({"accentDark": "#FF0000"})").accentDark == Color{1.0f, 0.0f, 0.0f, 1.0f});
}

TEST_CASE("saving to an impossible place reports an error") {
    const TemporaryFolder folder;
    CHECK_THROWS_AS(saveSettings({}, folder.path / "missing" / "settings.json"), std::runtime_error);
}

TEST_CASE("each theme has its own accent") {
    Settings s;
    s.accent() = {1.0f, 0.0f, 0.0f, 1.0f};
    s.theme = ThemeId::Light;
    CHECK(s.accent() == kDefaultAccentLight);
    CHECK(s.accentDark == Color{1.0f, 0.0f, 0.0f, 1.0f});
}
