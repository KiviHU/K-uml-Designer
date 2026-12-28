#include "diagrams/common/registry.h"
#include "diagrams/sequence/sequence_type.h"

namespace kuml {

void registerSequenceDiagram(DiagramTypeRegistry& registry) {
    registry.add(std::make_unique<sequence::SequenceDiagramType>());
}

} // namespace kuml
