#pragma once

#include "ui/app_context.h"

#include <string>

namespace kuml {

// Selects an element and its views on the active diagram.
void selectElement(AppContext& context, ElementId element);

// The same, but first switches to a diagram that shows the element, if the
// active one does not. An element without own views counts as shown where its
// closest owner is, for example an attribute in its class.
void revealElement(AppContext& context, ElementId element);

void selectDiagram(AppContext& context, DiagramId diagram);

// The name, or "source -> target" for an unnamed relationship; may be empty.
std::string displayName(const Project& project, ElementId element);
std::string typeName(ElementKind kind); // translated, like the next one
std::string typeName(DiagramKind kind);

} // namespace kuml
