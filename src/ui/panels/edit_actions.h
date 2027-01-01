#pragma once

// What the commands on the selection and the active diagram do. Each is one
// undo step. Call them inside an ImGui frame, as they may measure text.

#include "ui/app_context.h"
#include "ui/panels/commands.h"
#include "ui/panels/navigation.h"

namespace kuml {

// Runs the commands that need nothing but the context: undo, redo, deleting,
// fitting, arranging and zooming. Returns false for all others.
bool runEditCommand(AppContext& context, Command command);

// Carries out a deletion without asking.
void eraseNow(AppContext& context, const Deletion& deletion);

// Creates a diagram and shows it; see createDiagramFor() for the meaning of
// `place`. An empty id means the whole project. A new behavior for a use case
// elaborates it and belongs to its class, if it has one.
void createDiagram(AppContext& context, DiagramKind kind, ElementId place);
void deleteDiagram(AppContext& context, DiagramId diagram);
// Creates a package in the nearest package around `place`, and selects it.
void createPackage(AppContext& context, ElementId place);
// Like Command::Delete, this asks first if the deletion has effects elsewhere.
void deleteElement(AppContext& context, ElementId element);

// The five kinds as menu entries; empty if none was chosen.
std::optional<DiagramKind> diagramKindMenu();

} // namespace kuml
