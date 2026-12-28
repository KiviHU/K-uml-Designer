#include "ui/settings/settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace kuml {

namespace {

using Json = nlohmann::json;

constexpr std::array<std::pair<ThemeId, const char*>, 2> kThemes{{
    {ThemeId::Dark, "dark"},
    {ThemeId::Light, "light"},
}};
constexpr std::array<std::pair<Severity, const char*>, 4> kSeverities{{
    {Severity::Off, "off"},
    {Severity::Info, "info"},
    {Severity::Warning, "warning"},
    {Severity::Error, "error"},
}};

template <class T, std::size_t N>
std::string toName(const std::array<std::pair<T, const char*>, N>& names, T value) {
    for (const auto& [candidate, name] : names)
        if (candidate == value)
            return name;
    return {};
}

template <class T, std::size_t N>
std::optional<T> fromName(const std::array<std::pair<T, const char*>, N>& names, const std::string& text) {
    for (const auto& [value, name] : names)
        if (text == name)
            return value;
    return std::nullopt;
}

// The text under a key, or an empty one if there is none.
std::string text(const Json& object, const char* key) {
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::string toHex(const Color& color) {
    const auto byte = [](float v) {
        return static_cast<unsigned>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
    };
    std::array<char, 8> hex{};
    std::snprintf(hex.data(), hex.size(), "#%02x%02x%02x", byte(color.r), byte(color.g), byte(color.b));
    return hex.data();
}

std::optional<Color> fromHex(const std::string& hex) {
    if (hex.size() != 7 || hex[0] != '#' ||
        hex.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
        return std::nullopt;
    const auto channel = [&](std::size_t at) {
        return static_cast<float>(std::stoi(hex.substr(at, 2), nullptr, 16)) / 255.0f;
    };
    return Color{channel(1), channel(3), channel(5), 1.0f};
}

} // namespace

Settings loadSettings(const std::filesystem::path& file) {
    Settings settings;
    Json json;
    try {
        std::ifstream in(file, std::ios::binary);
        json = Json::parse(in, nullptr, /*allow_exceptions=*/false);
    } catch (const std::exception&) { // reading itself can fail, for example on a folder
        return settings;
    }
    if (!json.is_object())
        return settings;

    settings.language = text(json, "language");
    settings.theme = fromName(kThemes, text(json, "theme")).value_or(settings.theme);
    settings.accentDark = fromHex(text(json, "accentDark")).value_or(settings.accentDark);
    settings.accentLight = fromHex(text(json, "accentLight")).value_or(settings.accentLight);
    if (const auto rules = json.find("rules"); rules != json.end() && rules->is_object())
        for (const auto& [id, value] : rules->items())
            if (const auto severity = fromName(kSeverities, text(*rules, id.c_str())))
                settings.rules[id] = *severity;
    if (const auto hidden = json.find("hiddenPanels"); hidden != json.end() && hidden->is_array())
        for (const Json& id : *hidden)
            if (id.is_string())
                settings.hiddenPanels.insert(id.get<std::string>());
    return settings;
}

void saveSettings(const Settings& settings, const std::filesystem::path& file) {
    Json json;
    json["language"] = settings.language;
    json["theme"] = toName(kThemes, settings.theme);
    json["accentDark"] = toHex(settings.accentDark);
    json["accentLight"] = toHex(settings.accentLight);
    json["rules"] = Json::object();
    for (const auto& [id, severity] : settings.rules)
        json["rules"][id] = toName(kSeverities, severity);
    json["hiddenPanels"] = settings.hiddenPanels;

    std::filesystem::path temporary = file;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << json.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';
        out.close();
        if (!out)
            throw std::runtime_error("Cannot write the settings file");
    }
    std::error_code error;
    std::filesystem::rename(temporary, file, error);
    if (error)
        throw std::runtime_error("Cannot replace the settings file: " + error.message());
}

} // namespace kuml
