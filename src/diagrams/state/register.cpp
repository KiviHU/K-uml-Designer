#include "diagrams/common/registry.h"
#include "diagrams/state/state_diagram.h"

namespace kuml {

void registerStateDiagram(DiagramTypeRegistry& registry) { registry.add(std::make_unique<StateDiagramType>()); }

} // namespace kuml
