#include "ui/theme/accent.h"
#include "ui/theme/theme.h"

#include "headless.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace kuml;

namespace {

constexpr Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};

float distance(const Color& a, const Color& b) {
    return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
}

std::vector<Color> allAccents() {
    std::vector<Color> colors;
    for (int r = 0; r <= 5; ++r)
        for (int g = 0; g <= 5; ++g)
            for (int b = 0; b <= 5; ++b)
                colors.push_back({static_cast<float>(r) / 5, static_cast<float>(g) / 5, static_cast<float>(b) / 5, 1.0f});
    return colors;
}

Color color(ImGuiCol index) {
    const ImVec4& c = ImGui::GetStyle().Colors[index];
    return {c.x, c.y, c.z, c.w};
}

} // namespace

TEST_CASE("contrast follows WCAG") {
    CHECK(contrast(kBlack, kWhite) == doctest::Approx(21.0));
    CHECK(contrast(kWhite, kBlack) == doctest::Approx(21.0));
    CHECK(contrast(kWhite, kWhite) == doctest::Approx(1.0));
    // #777777 on white is the well-known colour that just misses 4.5.
    const float grey = 0x77 / 255.0f;
    CHECK(contrast({grey, grey, grey, 1.0f}, kWhite) == doctest::Approx(4.48).epsilon(0.002));
}

TEST_CASE("text on the accent is black or white") {
    CHECK(textOn(kBlack) == kWhite);
    CHECK(textOn(kWhite) == kBlack);
    CHECK(textOn({1.0f, 1.0f, 0.0f, 1.0f}) == kBlack);
    CHECK(textOn({0.0f, 0.0f, 0.6f, 1.0f}) == kWhite);
}

TEST_CASE("every accent gives readable and distinguishable shades in both themes") {
    for (const ThemeId theme : {ThemeId::Dark, ThemeId::Light}) {
        for (const Color& accent : allAccents()) {
            CAPTURE(accent.r);
            CAPTURE(accent.g);
            CAPTURE(accent.b);
            Settings settings;
            settings.theme = theme;
            settings.accent() = accent;
            const AccentShades s = accentShades(settings);
            CHECK(s.base == accent);
            CHECK((s.text == kBlack || s.text == kWhite));
            for (const Color& fill : {s.base, s.hover, s.active})
                CHECK(contrast(fill, s.text) >= 4.5f);
            CHECK(distance(s.base, s.hover) > 0.03f);
            CHECK(distance(s.hover, s.active) > 0.03f);

            const DiagramColors diagram = diagramColors(settings);
            CHECK(contrast(diagram.selection, diagram.background) >= 3.0f);
        }
    }
}

TEST_CASE("the normal text stays readable on every surface of both themes") {
    const test::Headless ui;
    for (const ThemeId theme : {ThemeId::Dark, ThemeId::Light}) {
        for (const Color& accent : allAccents()) {
            Settings settings;
            settings.theme = theme;
            settings.accent() = accent;
            applyTheme(settings);
            const Color window = color(ImGuiCol_WindowBg);
            for (const ImGuiCol surface :
                 {ImGuiCol_WindowBg, ImGuiCol_PopupBg, ImGuiCol_MenuBarBg, ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered,
                  ImGuiCol_FrameBgActive, ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive,
                  ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_Tab, ImGuiCol_TabHovered,
                  ImGuiCol_TabSelected, ImGuiCol_TextSelectedBg, ImGuiCol_TableHeaderBg}) {
                CAPTURE(ImGui::GetStyleColorName(surface));
                CHECK(contrast(color(ImGuiCol_Text), color(surface)) >= 4.5f);
            }
            CHECK(contrast(color(ImGuiCol_TextDisabled), window) >= 4.5f);
            CHECK(contrast(color(ImGuiCol_TabSelectedOverline), window) >= 3.0f);
            CHECK(contrast(color(ImGuiCol_CheckMark), color(ImGuiCol_FrameBg)) >= 3.0f);
            for (const Severity severity : {Severity::Off, Severity::Info, Severity::Warning, Severity::Error})
                CHECK(contrast(severityColor(theme, severity), window) >= 4.5f);
        }
    }
}

TEST_CASE("switching themes changes the shape and leaves nothing behind") {
    const test::Headless ui;
    Settings light;
    light.theme = ThemeId::Light;
    applyTheme({});
    const ImGuiStyle dark = ImGui::GetStyle();
    applyTheme(light);
    CHECK(ImGui::GetStyle().FrameRounding != dark.FrameRounding);
    CHECK(ImGui::GetStyle().ItemSpacing.y != dark.ItemSpacing.y);
    CHECK(gridLook(ThemeId::Light).style != gridLook(ThemeId::Dark).style);
    applyTheme({});
    CHECK(ImGui::GetStyle().FrameRounding == dark.FrameRounding);
    CHECK(ImGui::GetStyle().FramePadding.x == dark.FramePadding.x);
    CHECK(ImGui::GetStyle().FrameBorderSize == dark.FrameBorderSize);
    CHECK(ImGui::GetStyle().TabBarOverlineSize == dark.TabBarOverlineSize);
}

TEST_CASE("the four font styles are loaded and know the characters of all languages") {
    const test::Headless ui;
    for (const FontStyle style : {FontStyle::Regular, FontStyle::Bold, FontStyle::Italic, FontStyle::BoldItalic}) {
        ImFont* font = fontFor(style);
        REQUIRE(font);
        for (const unsigned c : {0x151U, 0x171U, 0xDFU, 0xABU, 0xBBU, 0x201EU, 0x201CU, 0x2026U, 0x2013U}) {
            CAPTURE(c);
            CHECK(font->IsGlyphInFont(static_cast<ImWchar>(c)));
        }
    }
    CHECK(fontFor(FontStyle::Regular) != fontFor(FontStyle::Bold));
}
