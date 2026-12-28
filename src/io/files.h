#pragma once

#include <filesystem>
#include <string>

namespace kuml {

// Both work with bytes and throw std::runtime_error with English technical text.
std::string readFile(const std::filesystem::path& path);
// Writes to a temporary file first and then renames it, so a failed save never
// destroys the previous version.
void writeFile(const std::filesystem::path& path, const std::string& text);

} // namespace kuml
