#pragma once

// The native .kuml format: versioned, deterministic JSON. Implemented by task A.

#include "core/project.h"

#include <filesystem>
#include <string>

namespace kuml {

std::string toKuml(const Project& project);
Project fromKuml(const std::string& text); // throws std::runtime_error

// Writes to a temporary file first and then renames it, so a failed save never
// destroys the previous version.
void saveKuml(const Project& project, const std::filesystem::path& path);
Project loadKuml(const std::filesystem::path& path);

} // namespace kuml
