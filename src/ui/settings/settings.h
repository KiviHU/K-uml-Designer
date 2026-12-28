#pragma once

#include "canvas/painter.h"
#include "validate/rule.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace kuml {

enum class ThemeId : std::uint8_t { Dark, Light };

struct Settings {
    std::string language; // empty: follow the system
    ThemeId theme = ThemeId::Dark;
    Color accentDark{0.26f, 0.59f, 0.98f, 1.0f};
    Color accentLight{0.10f, 0.42f, 0.80f, 1.0f};
    RuleSettings rules;
};

// Implemented by task C. Loading never fails: broken values become defaults.
Settings loadSettings(const std::filesystem::path& file);
void saveSettings(const Settings& settings, const std::filesystem::path& file);

} // namespace kuml
