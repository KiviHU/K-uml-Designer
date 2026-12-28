#include "i18n/translator.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <stdexcept>

namespace kuml {

void Translator::load(const std::filesystem::path& directory) {
    decltype(languages_) loaded;
    for (const auto& folder : std::filesystem::directory_iterator(directory)) {
        if (!folder.is_directory())
            continue;
        auto& texts = loaded[folder.path().filename().string()];
        for (const auto& file : std::filesystem::directory_iterator(folder.path())) {
            if (file.path().extension() != ".json")
                continue;
            const std::string module = file.path().stem().string();
            try {
                std::ifstream in(file.path(), std::ios::binary);
                const auto json = nlohmann::json::parse(in);
                for (const auto& [key, value] : json.items())
                    texts[module + "." + key] = value.get<std::string>();
            } catch (const nlohmann::json::exception& e) {
                throw std::runtime_error("Cannot read language file " + folder.path().filename().string() +
                                         "/" + module + ".json: " + e.what());
            }
        }
    }
    if (!loaded.contains(kFallback))
        throw std::runtime_error("The English language files are missing");
    languages_ = std::move(loaded);
    missing_.clear();
    if (!languages_.contains(language_))
        language_ = kFallback;
}

std::vector<std::string> Translator::languages() const {
    std::vector<std::string> codes;
    for (const auto& [code, texts] : languages_)
        codes.push_back(code);
    return codes;
}

bool Translator::setLanguage(const std::string& code) {
    if (!languages_.contains(code))
        return false;
    language_ = code;
    return true;
}

std::string Translator::match(std::string_view locale) const {
    const std::string code(locale.substr(0, locale.find_first_of("_-.")));
    return languages_.contains(code) ? code : kFallback;
}

const char* Translator::text(std::string_view key) const { return textIn(language_, key); }

const char* Translator::textIn(const std::string& language, std::string_view key) const {
    for (const std::string& code : {language, std::string(kFallback)}) {
        const auto texts = languages_.find(code);
        if (texts == languages_.end())
            continue;
        const auto it = texts->second.find(key);
        if (it != texts->second.end())
            return it->second.c_str();
    }
    return missing_.emplace(key).first->c_str();
}

std::string Translator::format(std::string_view key, const TextArgs& args) const {
    const std::string_view pattern = text(key);
    std::string result;
    // Single pass, so braces inside a value (a user's text) are left alone.
    for (std::size_t i = 0; i < pattern.size();) {
        const std::size_t close = pattern[i] == '{' ? pattern.find('}', i) : std::string_view::npos;
        bool replaced = false;
        if (close != std::string_view::npos) {
            const std::string_view name = pattern.substr(i + 1, close - i - 1);
            for (const auto& [argument, value] : args) {
                if (argument == name) {
                    result += value;
                    i = close + 1;
                    replaced = true;
                    break;
                }
            }
        }
        if (!replaced)
            result += pattern[i++];
    }
    return result;
}

Translator& translator() {
    static Translator instance;
    return instance;
}

} // namespace kuml
