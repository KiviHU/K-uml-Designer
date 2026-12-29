#include "diagrams/common/registry.h"
#include "diagrams/usecase/usecase_diagram.h"

#include <memory>

namespace kuml {

void registerUseCaseDiagram(DiagramTypeRegistry& registry) { registry.add(std::make_unique<UseCaseDiagramType>()); }

} // namespace kuml
