#include "diagrams/sequence/model.h"

#include "core/query/query.h"

namespace kuml::sequence {

const Element* findKind(const Project& project, ElementId id, ElementKind kind) {
    const Element* element = project.find(id);
    return element && element->kind == kind ? element : nullptr;
}

const OccurrenceData* occurrence(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->tryAs<OccurrenceData>() : nullptr;
}

const MessageData* message(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->tryAs<MessageData>() : nullptr;
}

bool isTimed(ElementKind kind) {
    switch (kind) {
    case ElementKind::MessageOccurrence: case ElementKind::DestructionOccurrence:
    case ElementKind::ExecutionSpecification: case ElementKind::CombinedFragment:
    case ElementKind::InteractionUse:
        return true;
    default:
        return false;
    }
}

ElementId containerOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    const Element* owner = element ? project.find(element->owner) : nullptr;
    const bool timed = owner && (owner->kind == ElementKind::Interaction || owner->kind == ElementKind::InteractionOperand);
    return timed ? owner->id : ElementId{};
}

std::vector<ElementId> operandsOf(const Project& project, ElementId fragment) {
    std::vector<ElementId> operands;
    if (const Element* element = project.find(fragment))
        for (const ElementId id : element->children)
            if (findKind(project, id, ElementKind::InteractionOperand))
                operands.push_back(id);
    return operands;
}

bool hasSeveralOperands(InteractionOperator op) {
    return op == InteractionOperator::Alt || op == InteractionOperator::Par;
}

ElementId lifelineOf(const Project& project, ElementId event) {
    const OccurrenceData* data = occurrence(project, event);
    return data && findKind(project, data->covered, ElementKind::Lifeline) ? data->covered : ElementId{};
}

ElementId replyOf(const Project& project, ElementId call) {
    for (const auto& [id, element] : project.elements())
        if (const auto* data = element.tryAs<MessageData>(); data && data->sort == MessageSort::Reply && data->replyTo == call)
            return id;
    return {};
}

const char* operatorName(InteractionOperator op) {
    switch (op) {
    case InteractionOperator::Alt: return "alt";
    case InteractionOperator::Opt: return "opt";
    case InteractionOperator::Loop: return "loop";
    case InteractionOperator::Par: return "par";
    case InteractionOperator::Break: return "break";
    }
    return "alt";
}

std::string operatorText(const Project& project, ElementId fragment) {
    const Element* element = findKind(project, fragment, ElementKind::CombinedFragment);
    if (!element)
        return {};
    const InteractionOperator op = element->as<CombinedFragmentData>().interactionOperator;
    std::string text = operatorName(op);
    const std::vector<ElementId> operands = operandsOf(project, fragment);
    if (op == InteractionOperator::Loop && !operands.empty()) {
        const auto& data = project.get(operands.front()).as<OperandData>();
        if (!data.minInt.empty())
            text += '(' + data.minInt + (data.maxInt.empty() ? "" : ", " + data.maxInt) + ')';
        else if (!data.maxInt.empty())
            text += "(0, " + data.maxInt + ')';
    }
    return text;
}

std::vector<ElementId> operationsFor(const Project& project, const MessageData& call) {
    const ElementId receiver = lifelineClass(project, lifelineOf(project, call.receiveEvent));
    if (!receiver || (call.sort != MessageSort::SynchCall && call.sort != MessageSort::AsynchCall))
        return {};
    return accessibleOperations(project, lifelineClass(project, lifelineOf(project, call.sendEvent)), receiver);
}

} // namespace kuml::sequence
