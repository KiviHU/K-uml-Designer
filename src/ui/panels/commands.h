#pragma once

// The commands of the main menu. Menu entry, shortcut and availability come
// from one table, so they cannot disagree.

#include "ui/app_context.h"

#include <cstdint>
#include <optional>
#include <string>

namespace kuml {

enum class Command : std::uint8_t {
    NewProject, Open, Save, SaveAs, ImportXmi, ExportXmi,
    Insert, // diagrams of another file into this project
    Settings, Quit, Undo, Redo,
    Delete,     // the selected elements, from the model and all diagrams
    RemoveView, // only from this diagram
    FitToContent, Arrange, ZoomToFit,
    Back, Forward, // through the visited diagrams
    Validate,
};

// False for commands that make no sense now or whose function does not exist yet.
bool isAvailable(const AppContext& context, Command command);

// Draws the entry with its translated name and shortcut; true if it was chosen.
bool commandMenuItem(const AppContext& context, Command command);
bool commandButton(const AppContext& context, Command command);

// The command whose shortcut was pressed. Call once per frame. Nothing is
// reported during a drag, while a text field is edited (it has its own undo)
// or while a popup is open.
std::optional<Command> pressedShortcut(const AppContext& context);

// "Ctrl+Shift+S" with the key names of the active language; empty without a shortcut.
std::string shortcutText(Command command);

// "Shop* – K-uml Designer"; the star means unsaved changes.
std::string projectName(const AppContext& context);
std::string windowTitle(const AppContext& context);

} // namespace kuml
