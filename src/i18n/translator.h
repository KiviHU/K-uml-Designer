#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kuml {

// Values for named placeholders: {{"class", "Order"}} fills "{class}".
using TextArgs = std::vector<std::pair<std::string, std::string>>;

// Texts of the user interface. Each language is a folder below the language
// directory and each module a JSON file in it: "File" stored as "menu.file" in
// lang/en/app.json has the key "app.menu.file". UI thread only.
class Translator {
public:
    static constexpr const char* kFallback = "en";

    // Loads every language folder. Throws std::runtime_error if a file is
    // malformed or English is missing.
    void load(const std::filesystem::path& directory);

    std::vector<std::string> languages() const;
    const std::string& language() const { return language_; }
    bool setLanguage(const std::string& code); // false if there is no such language

    // The best match for a system locale such as "hu_HU" or "de"; English if none.
    std::string match(std::string_view locale) const;

    // Falls back to English, then to the key itself. The pointer stays valid
    // until load() is called again.
    const char* text(std::string_view key) const;
    const char* textIn(const std::string& language, std::string_view key) const;
    std::string format(std::string_view key, const TextArgs& args) const;

    // All texts of one language, for consistency checks.
    const std::map<std::string, std::string, std::less<>>& texts(const std::string& language) const {
        return languages_.at(language);
    }

private:
    std::map<std::string, std::map<std::string, std::string, std::less<>>> languages_;
    std::string language_ = kFallback;
    mutable std::set<std::string, std::less<>> missing_;
};

// The instance used by the application.
Translator& translator();

inline const char* tr(std::string_view key) { return translator().text(key); }
inline std::string tr(std::string_view key, const TextArgs& args) { return translator().format(key, args); }

} // namespace kuml
