#pragma once

#include "canvas/painter.h"
#include "validate/rule.h"

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>

namespace kuml {

enum class ThemeId : std::uint8_t { Dark, Light };

inline constexpr Color kDefaultAccentDark{0.20f, 0.60f, 1.0f, 1.0f};
inline constexpr Color kDefaultAccentLight{0.0f, 0.40f, 0.80f, 1.0f};

struct Settings {
    std::string language; // empty: follow the system
    ThemeId theme = ThemeId::Dark;
    Color accentDark = kDefaultAccentDark; // each theme keeps its own
    Color accentLight = kDefaultAccentLight;
    RuleSettings rules;
    std::set<std::string> hiddenPanels; // ids; ImGui's layout file does not store this

    Color& accent() { return theme == ThemeId::Dark ? accentDark : accentLight; }
    const Color& accent() const { return theme == ThemeId::Dark ? accentDark : accentLight; }
    friend bool operator==(const Settings&, const Settings&) = default;
};

constexpr Color defaultAccent(ThemeId theme) {
    return theme == ThemeId::Dark ? kDefaultAccentDark : kDefaultAccentLight;
}

// Never fails: missing or broken values become defaults, one by one.
Settings loadSettings(const std::filesystem::path& file);
// Replaces the file in one step. Throws std::runtime_error if it cannot be written.
void saveSettings(const Settings& settings, const std::filesystem::path& file);

} // namespace kuml
