#include "core/model/element.h"
#include "i18n/translator.h"

#include <doctest/doctest.h>

#include <set>
#include <string>

using namespace kuml;

namespace {

Translator loadAll() {
    Translator t;
    t.load(std::filesystem::path(KUML_ASSETS_DIR) / "lang");
    return t;
}

std::multiset<std::string> placeholders(const std::string& text) {
    std::multiset<std::string> names;
    for (std::size_t open = text.find('{'); open != std::string::npos; open = text.find('{', open + 1)) {
        const std::size_t close = text.find('}', open);
        if (close != std::string::npos)
            names.insert(text.substr(open, close - open + 1));
    }
    return names;
}

} // namespace

TEST_CASE("English, German and Hungarian have the same keys and placeholders") {
    const Translator t = loadAll();
    CHECK(t.languages() == std::vector<std::string>{"de", "en", "hu"});
    const auto& english = t.texts("en");
    for (const std::string& code : t.languages()) {
        const auto& texts = t.texts(code);
        for (const auto& [key, text] : english) {
            CAPTURE(code);
            CAPTURE(key);
            REQUIRE(texts.contains(key));
            CHECK_FALSE(texts.at(key).empty());
            CHECK(placeholders(texts.at(key)) == placeholders(text));
        }
        for (const auto& [key, text] : texts) {
            CAPTURE(code);
            CAPTURE(key);
            CHECK(english.contains(key));
        }
    }
}

TEST_CASE("every element kind has a name") {
    const Translator t = loadAll();
    for (int i = 0; i <= static_cast<int>(ElementKind::InteractionUse); ++i)
        CHECK(t.texts("en").contains(std::string("element.") + kindName(static_cast<ElementKind>(i))));
}

TEST_CASE("switching, matching and fallback") {
    Translator t = loadAll();
    CHECK(std::string(t.text("app.menu.file")) == "File");
    CHECK(t.setLanguage("hu"));
    CHECK(std::string(t.text("app.menu.file")) == "Fájl");
    CHECK_FALSE(t.setLanguage("xx"));
    CHECK(t.language() == "hu");
    CHECK(std::string(t.text("no.such.key")) == "no.such.key");

    CHECK(t.match("hu_HU.UTF-8") == "hu");
    CHECK(t.match("de-AT") == "de");
    CHECK(t.match("fr_FR") == "en");
    CHECK(t.match("") == "en");
}

TEST_CASE("placeholders follow the word order of the language") {
    Translator t = loadAll();
    CHECK(t.format("edit.create", {{"name", "Order"}}) == "Create Order");
    t.setLanguage("de");
    CHECK(t.format("edit.create", {{"name", "Order"}}) == "Order erstellen");
    CHECK(t.format("edit.create", {{"name", "{name}"}}) == "{name} erstellen"); // not expanded again
    CHECK(t.format("edit.create", {}) == "{name} erstellen");
}
