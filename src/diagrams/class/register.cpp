#include "diagrams/class/class_diagram.h"
#include "diagrams/common/registry.h"

#include <memory>

namespace kuml {

void registerClassDiagram(DiagramTypeRegistry& registry) { registry.add(std::make_unique<ClassDiagramType>()); }

} // namespace kuml
