#include "diagrams/activity/activity_diagram.h"
#include "diagrams/common/registry.h"

namespace kuml {

void registerActivityDiagram(DiagramTypeRegistry& registry) { registry.add(std::make_unique<ActivityDiagramType>()); }

} // namespace kuml
