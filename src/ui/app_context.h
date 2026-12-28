#pragma once

#include "canvas/diagram_type.h"
#include "core/command/transaction.h"
#include "core/project.h"
#include "core/view/selection.h"
#include "ui/settings/settings.h"
#include "validate/rule.h"

#include <filesystem>
#include <string>
#include <vector>

namespace kuml {

// The state that all panels share. Owned by the application.
struct AppContext {
    Project project = Project::create();
    std::filesystem::path projectFile; // empty: never saved
    CommandStack stack;
    Selection selection;
    std::string activeTool; // Tool::id chosen in the toolbox; empty: select and move
    Settings settings;
    std::string systemLanguage = "en"; // used while settings.language is empty
    std::vector<Diagnostic> diagnostics; // of the latest validation
    DiagramTypeRegistry diagramTypes;
    RuleRegistry rules;

    ViewId openProperties; // set to open the properties dialog for a view
};

} // namespace kuml
