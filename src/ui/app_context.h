#pragma once

#include "canvas/canvas.h"
#include "canvas/diagram_type.h"
#include "core/command/transaction.h"
#include "core/project.h"
#include "core/view/selection.h"
#include "ui/settings/settings.h"
#include "validate/rule.h"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace kuml {

class PropertiesDialog;
struct NavigationState;

// Another project, of which the user chooses what comes into the open one.
struct InsertionOffer {
    Project project;
    std::string name; // of the file, for the package that will hold it
    std::set<DiagramId> chosen;
};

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
    bool validateNow = true;             // without waiting for a pause in editing
    DiagramTypeRegistry diagramTypes;
    RuleRegistry rules;

    std::vector<DiagramId> openDiagrams;  // tabs of the diagram panel, in order
    std::map<DiagramId, Canvas> canvases; // each keeps its own zoom and position

    // Set to show a message box: a translated sentence and a technical detail.
    std::string error;
    std::string errorDetail;

    // Set to list what an import or export left out; all texts are translated.
    struct Report {
        std::string summary; // empty: nothing to show
        std::vector<std::string> lines;
    };
    Report report;

    std::optional<InsertionOffer> insertion; // the dialog is open while this is set

    ViewId openProperties; // set to open the properties dialog for a view

    // Private to dialogs/properties_dialog.cpp and panels/navigation.cpp. They are
    // here so that they end with the context; null until needed.
    std::shared_ptr<PropertiesDialog> propertiesDialog;
    mutable std::shared_ptr<NavigationState> navigation;
};

} // namespace kuml
