#pragma once

#include "canvas/diagram_type.h"

namespace kuml {

DiagramTypeRegistry createDiagramTypes(); // all diagram types of the application

// One function per folder, each owned by one task.
void registerClassDiagram(DiagramTypeRegistry& registry);    // task G
void registerUseCaseDiagram(DiagramTypeRegistry& registry);  // task H
void registerStateDiagram(DiagramTypeRegistry& registry);    // task I
void registerActivityDiagram(DiagramTypeRegistry& registry); // task J
void registerSequenceDiagram(DiagramTypeRegistry& registry); // task K

} // namespace kuml
