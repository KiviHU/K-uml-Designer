#pragma once

// Opening and saving the project of the application.

#include "ui/app_context.h"

#include <filesystem>

namespace kuml {

// Shows another project. Undo history, selection and tabs start anew.
void setProject(AppContext& context, Project project, std::filesystem::path file = {});

// Both return false and set context.error if they fail; the open project and
// its file name then stay as they are.
bool openDocument(AppContext& context, const std::filesystem::path& file);
bool saveDocument(AppContext& context, const std::filesystem::path& file);

// Appends ".kuml" unless the name already ends with it.
std::filesystem::path withKumlExtension(std::filesystem::path file);

} // namespace kuml
