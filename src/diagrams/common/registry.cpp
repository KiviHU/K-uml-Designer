#include "diagrams/common/registry.h"

namespace kuml {

DiagramTypeRegistry createDiagramTypes() {
    DiagramTypeRegistry registry;
    registerClassDiagram(registry);
    registerUseCaseDiagram(registry);
    registerStateDiagram(registry);
    registerActivityDiagram(registry);
    registerSequenceDiagram(registry);
    return registry;
}

} // namespace kuml
