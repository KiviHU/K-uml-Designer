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

// XMI, for other tools. They also set context.report if something was left
// out. An imported model is a new, unsaved project; a file without our layout
// gets diagrams made and arranged for it. Exporting does not count as saving.
bool importDocument(AppContext& context, const std::filesystem::path& file);
bool exportDocument(AppContext& context, const std::filesystem::path& file);

// Bringing diagrams of a .kuml or XMI file into the open project: reads the file
// into context.insertion, where the user chooses. insertChosen() then copies them
// with the elements they need, as one undo step; see core/command/merge.h.
bool readForInsertion(AppContext& context, const std::filesystem::path& file);
void insertChosen(AppContext& context);

// Appends the extension unless the name already ends with it.
std::filesystem::path withKumlExtension(std::filesystem::path file);
std::filesystem::path withXmiExtension(std::filesystem::path file); // also accepts .uml and .xml
bool isXmiFile(const std::filesystem::path& file); // by its extension

} // namespace kuml
