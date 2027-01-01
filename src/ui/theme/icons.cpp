#include "ui/theme/icons.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace kuml {

namespace {

enum class Head { None, Open, Filled, Triangle, Diamond, FilledDiamond };

// Draws on a grid of 16 by 16 units.
class Pen {
public:
    Pen(ImDrawList& list, ImVec2 origin, float size, ImU32 color)
        : list_(list), origin_(origin), unit_(size / 16.0f), color_(color),
          tint_(ImGui::GetColorU32(color, 0.18f)), width_(std::max(1.0f, 1.2f * size / 16.0f)) {}

    void line(ImVec2 a, ImVec2 b) { list_.AddLine(at(a), at(b), color_, width_); }
    void dashed(ImVec2 a, ImVec2 b) {
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float length = std::hypot(dx, dy);
        constexpr float kOn = 2.6f;
        constexpr float kStep = 4.4f;
        for (float from = 0.0f; from < length; from += kStep) {
            const float to = std::min(from + kOn, length);
            line({a.x + dx * from / length, a.y + dy * from / length}, {a.x + dx * to / length, a.y + dy * to / length});
        }
    }
    void box(ImVec2 a, ImVec2 b, float rounding = 0.0f) {
        list_.AddRectFilled(at(a), at(b), tint_, rounding * unit_);
        list_.AddRect(at(a), at(b), color_, rounding * unit_, width_);
    }
    void solid(ImVec2 a, ImVec2 b) { list_.AddRectFilled(at(a), at(b), color_); }
    void ring(ImVec2 centre, float radius) {
        list_.AddCircleFilled(at(centre), radius * unit_, tint_);
        list_.AddCircle(at(centre), radius * unit_, color_, 0, width_);
    }
    void disc(ImVec2 centre, float radius) { list_.AddCircleFilled(at(centre), radius * unit_, color_); }
    void oval(ImVec2 centre, ImVec2 radius) {
        const ImVec2 r{radius.x * unit_, radius.y * unit_};
        list_.AddEllipseFilled(at(centre), r, tint_);
        list_.AddEllipse(at(centre), r, color_, 0.0f, 0, width_);
    }
    template <std::size_t N> void shape(const std::array<ImVec2, N>& points, bool filled = false) { // convex
        std::array<ImVec2, N> screen;
        std::ranges::transform(points, screen.begin(), [&](ImVec2 p) { return at(p); });
        list_.AddConvexPolyFilled(screen.data(), static_cast<int>(N), filled ? color_ : tint_);
        list_.AddPolyline(screen.data(), static_cast<int>(N), color_, width_, ImDrawFlags_Closed);
    }
    void cross(ImVec2 centre, float r) {
        line({centre.x - r, centre.y - r}, {centre.x + r, centre.y + r});
        line({centre.x - r, centre.y + r}, {centre.x + r, centre.y - r});
    }
    void arc(ImVec2 centre, float radius, float from, float to) { // clockwise, in turns from the right
        constexpr float kTurn = 2.0f * std::numbers::pi_v<float>;
        list_.PathArcTo(at(centre), radius * unit_, from * kTurn, to * kTurn);
        list_.PathStroke(color_, width_);
    }
    void letters(ImVec2 centre, const char* text, float height) {
        ImFont* font = ImGui::GetFont();
        const float size = height * unit_;
        const ImVec2 extent = font->CalcTextSizeA(size, 1000.0f, 0.0f, text);
        const ImVec2 c = at(centre);
        list_.AddText(font, size, {c.x - extent.x / 2.0f, c.y - extent.y / 2.0f}, color_, text);
    }
    // A line with a head at its end.
    void arrow(ImVec2 a, ImVec2 b, Head head, bool dash = false) {
        const float length = std::hypot(b.x - a.x, b.y - a.y);
        const ImVec2 d{(b.x - a.x) / length, (b.y - a.y) / length};
        const auto back = [&](float along, float across) {
            return ImVec2{b.x - d.x * along - d.y * across, b.y - d.y * along + d.x * across};
        };
        const float covered = head == Head::None || head == Head::Open ? 0.0f
                              : head == Head::Filled                  ? 4.0f
                              : head == Head::Triangle                ? 5.5f
                                                                      : 8.0f;
        dash ? dashed(a, back(covered, 0)) : line(a, back(covered, 0));
        switch (head) {
        case Head::None: break;
        case Head::Open:
            line(back(4.5f, 3), b);
            line(back(4.5f, -3), b);
            break;
        case Head::Filled: shape(std::array{b, back(5, 2.8f), back(5, -2.8f)}, true); break;
        case Head::Triangle: shape(std::array{b, back(5.5f, 3.8f), back(5.5f, -3.8f)}); break;
        case Head::Diamond: case Head::FilledDiamond:
            shape(std::array{b, back(4, 2.8f), back(8, 0), back(4, -2.8f)}, head == Head::FilledDiamond);
            break;
        }
    }

private:
    ImVec2 at(ImVec2 p) const { return {origin_.x + p.x * unit_, origin_.y + p.y * unit_}; }

    ImDrawList& list_;
    ImVec2 origin_;
    float unit_;
    ImU32 color_;
    ImU32 tint_;
    float width_;
};

constexpr ImVec2 kFrom{2, 14}; // relationships run from corner to corner
constexpr ImVec2 kTo{14, 2};

void diamond(Pen& pen, ImVec2 c, float r) {
    pen.shape(std::array{ImVec2{c.x, c.y - r}, ImVec2{c.x + r, c.y}, ImVec2{c.x, c.y + r}, ImVec2{c.x - r, c.y}});
}

void person(Pen& pen, float x, float scale) {
    const auto p = [&](float dx, float y) { return ImVec2{x + dx * scale, 8 + (y - 8) * scale}; };
    pen.ring(p(0, 3.6f), 2.4f * scale);
    pen.line(p(0, 6), p(0, 10.5f));
    pen.line(p(-4, 7.8f), p(4, 7.8f));
    pen.line(p(0, 10.5f), p(-3.5f, 15));
    pen.line(p(0, 10.5f), p(3.5f, 15));
}

void frame(Pen& pen) { // of an interaction or a fragment
    pen.box({1.5f, 2.5f}, {14.5f, 13.5f});
    pen.shape(std::array{ImVec2{1.5f, 2.5f}, ImVec2{6.5f, 2.5f}, ImVec2{6.5f, 4.5f}, ImVec2{5, 6}, ImVec2{1.5f, 6}});
}

void lifeline(Pen& pen, float x, float end) {
    pen.box({x - 3, 1.5f}, {x + 3, 5.5f});
    pen.dashed({x, 5.5f}, {x, end});
}

} // namespace

void drawIcon(ImDrawList& list, Icon icon, ImVec2 topLeft, float size, ImU32 color) {
    Pen pen(list, topLeft, size, color);
    switch (icon) {
    case Icon::None: break;
    case Icon::Select:
        pen.shape(std::array{ImVec2{4, 2}, ImVec2{12.5f, 9.5f}, ImVec2{4, 13}}, true);
        pen.line({8, 10}, {10.5f, 14.5f});
        break;

    case Icon::Package:
        pen.box({1.5f, 2.5f}, {7.5f, 5.5f});
        pen.box({1.5f, 5.5f}, {14.5f, 13.5f});
        break;
    case Icon::Class:
        pen.box({2, 2}, {14, 14});
        pen.line({2, 6}, {14, 6});
        pen.line({2, 10}, {14, 10});
        break;
    case Icon::Interface:
        pen.ring({8, 5.5f}, 4);
        pen.line({8, 9.5f}, {8, 15});
        break;
    case Icon::DataType:
        pen.box({2, 2}, {14, 14});
        pen.solid({2, 2}, {14, 6});
        break;
    case Icon::PrimitiveType:
        pen.box({2, 2}, {14, 14});
        pen.disc({8, 8}, 2.2f);
        break;
    case Icon::Enumeration:
        pen.box({2, 2}, {14, 14});
        for (const float y : {5.0f, 8.0f, 11.0f}) {
            pen.disc({5, y}, 0.9f);
            pen.line({7.5f, y}, {11.5f, y});
        }
        break;
    case Icon::Signal:
        pen.shape(std::array{ImVec2{1.5f, 3.5f}, ImVec2{10, 3.5f}, ImVec2{14.5f, 8}, ImVec2{10, 12.5f},
                             ImVec2{1.5f, 12.5f}});
        break;
    case Icon::Comment:
        pen.shape(std::array{ImVec2{2, 2.5f}, ImVec2{10, 2.5f}, ImVec2{14, 6.5f}, ImVec2{14, 13.5f}, ImVec2{2, 13.5f}});
        pen.line({10, 2.5f}, {10, 6.5f});
        pen.line({10, 6.5f}, {14, 6.5f});
        break;
    case Icon::Property: pen.box({4.5f, 4.5f}, {11.5f, 11.5f}, 1); break;
    case Icon::Operation: pen.letters({8, 7.5f}, "()", 14); break;
    case Icon::Parameter:
        pen.arrow({1.5f, 8}, {8, 8}, Head::Open);
        pen.ring({11.5f, 8}, 3);
        break;
    case Icon::Literal:
        pen.disc({4.5f, 8}, 1.5f);
        pen.line({7.5f, 8}, {13.5f, 8});
        break;

    case Icon::Association: pen.line(kFrom, kTo); break;
    case Icon::Aggregation: pen.arrow(kFrom, kTo, Head::Diamond); break;
    case Icon::Composition: pen.arrow(kFrom, kTo, Head::FilledDiamond); break;
    case Icon::Generalization: pen.arrow(kFrom, kTo, Head::Triangle); break;
    case Icon::Realization: pen.arrow(kFrom, kTo, Head::Triangle, true); break;
    case Icon::Dependency: pen.arrow(kFrom, kTo, Head::Open, true); break;
    case Icon::Anchor: pen.dashed(kFrom, kTo); break;

    case Icon::Actor: person(pen, 8, 1); break;
    case Icon::UseCase: pen.oval({8, 8}, {6.5f, 4.5f}); break;
    case Icon::Subject:
        pen.box({1.5f, 1.5f}, {14.5f, 14.5f});
        pen.oval({8, 9}, {4.5f, 2.8f});
        break;
    case Icon::ExtensionPoint:
        pen.oval({8, 8}, {6.5f, 4.5f});
        pen.line({2, 7}, {14, 7});
        pen.disc({8, 9.7f}, 1);
        break;
    case Icon::Include: // the letters tell the two apart, as «include» does on a diagram
        pen.arrow({1, 13}, {9, 2.5f}, Head::Open, true);
        pen.letters({12.3f, 9.5f}, "I", 13);
        break;
    case Icon::Extend:
        pen.arrow({1, 13}, {9, 2.5f}, Head::Open, true);
        pen.letters({12.3f, 9.5f}, "E", 13);
        break;

    case Icon::Region:
        pen.box({1.5f, 2.5f}, {14.5f, 13.5f}, 3);
        pen.dashed({8, 2.5f}, {8, 13.5f});
        break;
    case Icon::State:
        pen.box({1.5f, 3}, {14.5f, 13}, 3);
        pen.line({1.5f, 7}, {14.5f, 7});
        break;
    case Icon::Final:
        pen.ring({8, 8}, 5.5f);
        pen.disc({8, 8}, 3);
        break;
    case Icon::Initial: pen.disc({8, 8}, 5); break;
    case Icon::Choice: diamond(pen, {8, 8}, 6); break;
    case Icon::Junction: pen.disc({8, 8}, 3); break;
    case Icon::Fork: case Icon::Join: {
        const float one = icon == Icon::Fork ? 2.0f : 14.0f;
        const float two = 16.0f - one;
        pen.solid({2, 7}, {14, 9});
        pen.line({8, one}, {8, 8});
        pen.line({4.5f, two}, {4.5f, 8});
        pen.line({11.5f, two}, {11.5f, 8});
        break;
    }
    case Icon::ShallowHistory: case Icon::DeepHistory:
        pen.ring({8, 8}, 6.5f);
        pen.letters({8, 8}, icon == Icon::DeepHistory ? "H*" : "H", 10);
        break;
    case Icon::EntryPoint: pen.ring({8, 8}, 5); break;
    case Icon::CrossedCircle: // exit point and flow final look alike in UML too
        pen.ring({8, 8}, 5.5f);
        pen.cross({8, 8}, 3.9f);
        break;
    case Icon::Terminate: pen.cross({8, 8}, 5); break;
    case Icon::Transition: pen.arrow(kFrom, kTo, Head::Open); break;

    case Icon::Action: pen.box({1.5f, 4}, {14.5f, 12}, 3); break;
    case Icon::CallAction: // with the rake of an invocation
        pen.box({1.5f, 3}, {14.5f, 13}, 3);
        pen.line({8, 5}, {8, 11});
        pen.line({5, 8}, {11, 8});
        pen.line({5, 8}, {5, 11});
        pen.line({11, 8}, {11, 11});
        break;
    case Icon::ObjectNode: pen.box({2, 4}, {14, 12}); break;
    case Icon::ParameterNode: // on the border of its activity
        pen.line({10, 1.5f}, {10, 4.5f});
        pen.line({10, 11.5f}, {10, 14.5f});
        pen.line({10, 1.5f}, {15, 1.5f});
        pen.line({10, 14.5f}, {15, 14.5f});
        pen.box({3, 4.5f}, {13, 11.5f});
        break;
    case Icon::Decision: case Icon::Merge: {
        const float one = icon == Icon::Decision ? 1.0f : 15.0f;
        const float two = 16.0f - one;
        diamond(pen, {8, 8}, 4);
        pen.line({8, one}, {8, icon == Icon::Decision ? 4.0f : 12.0f});
        for (const float side : {-1.0f, 1.0f}) {
            pen.line({8 + 4 * side, 8}, {8 + 6 * side, 8});
            pen.line({8 + 6 * side, 8}, {8 + 6 * side, two});
        }
        break;
    }
    case Icon::Partition:
        pen.box({1.5f, 1.5f}, {14.5f, 14.5f});
        pen.line({8, 1.5f}, {8, 14.5f});
        pen.line({1.5f, 5}, {14.5f, 5});
        break;
    case Icon::ObjectFlow:
        pen.arrow(kFrom, kTo, Head::Open);
        pen.solid({1.0f, 10.5f}, {5.5f, 15.0f}); // where the line starts on a diagram, too
        break;

    case Icon::Lifeline: lifeline(pen, 8, 15); break;
    case Icon::Execution:
        pen.dashed({8, 1}, {8, 4});
        pen.box({6, 4}, {10, 12});
        pen.dashed({8, 12}, {8, 15});
        break;
    case Icon::Destruction:
        pen.dashed({8, 1}, {8, 9});
        pen.cross({8, 10}, 4);
        break;
    case Icon::Occurrence:
        pen.line({8, 1.5f}, {8, 14.5f});
        pen.disc({8, 8}, 2.5f);
        break;
    case Icon::Alt: case Icon::Operand:
        frame(pen);
        pen.dashed({1.5f, 9.5f}, {14.5f, 9.5f});
        break;
    case Icon::Opt:
        frame(pen);
        pen.letters({10, 9}, "?", 10);
        break;
    case Icon::Loop:
        frame(pen);
        pen.arc({10, 9}, 2.6f, 0.0f, 0.75f);
        pen.shape(std::array{ImVec2{9.8f, 4.6f}, ImVec2{12.4f, 6.4f}, ImVec2{9.8f, 8.2f}}, true);
        break;
    case Icon::Par:
        frame(pen);
        pen.line({8.7f, 6.5f}, {8.7f, 11.5f});
        pen.line({11.3f, 6.5f}, {11.3f, 11.5f});
        break;
    case Icon::Break:
        frame(pen);
        pen.cross({10, 9}, 2.3f);
        break;
    case Icon::InteractionUse:
        frame(pen);
        pen.arrow({6, 11}, {12, 6}, Head::Open);
        break;
    case Icon::SyncMessage: pen.arrow({1.5f, 8}, {14.5f, 8}, Head::Filled); break;
    case Icon::AsyncMessage: pen.arrow({1.5f, 8}, {14.5f, 8}, Head::Open); break;
    case Icon::SignalMessage:
        pen.arrow({1.5f, 11}, {14.5f, 11}, Head::Open);
        pen.shape(std::array{ImVec2{3, 2}, ImVec2{8, 2}, ImVec2{10.5f, 4.5f}, ImVec2{8, 7}, ImVec2{3, 7}});
        break;
    case Icon::ReplyMessage: pen.arrow({14.5f, 8}, {1.5f, 8}, Head::Open, true); break;
    case Icon::CreateMessage:
        pen.arrow({1, 8}, {9, 8}, Head::Open, true);
        pen.box({9.5f, 5}, {15, 11});
        break;
    case Icon::DeleteMessage:
        pen.arrow({1, 8}, {10, 8}, Head::Open);
        pen.cross({12, 8}, 3);
        break;
    case Icon::LostMessage:
        pen.arrow({1, 8}, {10, 8}, Head::Open);
        pen.disc({12.5f, 8}, 2.5f);
        break;
    case Icon::FoundMessage:
        pen.disc({3.5f, 8}, 2.5f);
        pen.arrow({6, 8}, {15, 8}, Head::Open);
        break;

    case Icon::ClassDiagram:
        pen.box({1.5f, 1.5f}, {8, 6.5f});
        pen.box({8, 9.5f}, {14.5f, 14.5f});
        pen.line({4.5f, 6.5f}, {4.5f, 12});
        pen.line({4.5f, 12}, {8, 12});
        break;
    case Icon::UseCaseDiagram:
        person(pen, 3.7f, 0.75f);
        pen.oval({11.2f, 8}, {3.8f, 2.8f});
        break;
    case Icon::StateMachine:
        pen.box({1, 2}, {8.5f, 6.5f}, 2);
        pen.box({7.5f, 9.5f}, {15, 14}, 2);
        pen.line({4, 6.5f}, {4, 11.8f});
        pen.arrow({4, 11.8f}, {7.5f, 11.8f}, Head::None);
        break;
    case Icon::Activity:
        pen.disc({8, 2.8f}, 2);
        pen.line({8, 4.8f}, {8, 8});
        pen.box({2, 8}, {14, 14}, 3);
        break;
    case Icon::Interaction:
        pen.box({1.5f, 1.5f}, {6, 4.5f});
        pen.box({10, 1.5f}, {14.5f, 4.5f});
        pen.line({3.8f, 4.5f}, {3.8f, 15});
        pen.line({12.2f, 4.5f}, {12.2f, 15});
        pen.arrow({3.8f, 9.5f}, {12.2f, 9.5f}, Head::Filled);
        break;
    }
}

namespace {

Icon associationIcon(const Project& project, const Element& element) {
    Icon icon = Icon::Association;
    for (const ElementId id : element.as<AssociationData>().memberEnds) {
        const Element* end = project.find(id);
        const PropertyData* data = end ? end->tryAs<PropertyData>() : nullptr;
        if (data && data->aggregation == Aggregation::Composite)
            return Icon::Composition;
        if (data && data->aggregation == Aggregation::Shared)
            icon = Icon::Aggregation;
    }
    return icon;
}

Icon pseudostateIcon(PseudostateKind kind) {
    switch (kind) {
    case PseudostateKind::Initial: return Icon::Initial;
    case PseudostateKind::DeepHistory: return Icon::DeepHistory;
    case PseudostateKind::ShallowHistory: return Icon::ShallowHistory;
    case PseudostateKind::Join: return Icon::Join;
    case PseudostateKind::Fork: return Icon::Fork;
    case PseudostateKind::Junction: return Icon::Junction;
    case PseudostateKind::Choice: return Icon::Choice;
    case PseudostateKind::EntryPoint: return Icon::EntryPoint;
    case PseudostateKind::ExitPoint: return Icon::CrossedCircle;
    case PseudostateKind::Terminate: return Icon::Terminate;
    }
    return Icon::None;
}

Icon messageIcon(const MessageData& message) {
    if (!message.receiveEvent)
        return Icon::LostMessage;
    if (!message.sendEvent)
        return Icon::FoundMessage;
    switch (message.sort) {
    case MessageSort::SynchCall: return Icon::SyncMessage;
    case MessageSort::AsynchCall: return Icon::AsyncMessage;
    case MessageSort::AsynchSignal: return Icon::SignalMessage;
    case MessageSort::CreateMessage: return Icon::CreateMessage;
    case MessageSort::DeleteMessage: return Icon::DeleteMessage;
    case MessageSort::Reply: return Icon::ReplyMessage;
    }
    return Icon::None;
}

Icon fragmentIcon(InteractionOperator op) {
    switch (op) {
    case InteractionOperator::Alt: return Icon::Alt;
    case InteractionOperator::Opt: return Icon::Opt;
    case InteractionOperator::Loop: return Icon::Loop;
    case InteractionOperator::Par: return Icon::Par;
    case InteractionOperator::Break: return Icon::Break;
    }
    return Icon::None;
}

} // namespace

Icon iconFor(const Project& project, const Element& element) {
    switch (element.kind) {
    case ElementKind::Package: return Icon::Package;
    case ElementKind::Class: return Icon::Class;
    case ElementKind::Interface: return Icon::Interface;
    case ElementKind::DataType: return Icon::DataType;
    case ElementKind::PrimitiveType: return Icon::PrimitiveType;
    case ElementKind::Enumeration: return Icon::Enumeration;
    case ElementKind::Signal: return Icon::Signal;
    case ElementKind::Comment: return Icon::Comment;
    case ElementKind::Property: return Icon::Property;
    case ElementKind::Operation: return Icon::Operation;
    case ElementKind::Parameter: return Icon::Parameter;
    case ElementKind::EnumerationLiteral: return Icon::Literal;
    case ElementKind::Association: return associationIcon(project, element);
    case ElementKind::Generalization: return Icon::Generalization;
    case ElementKind::InterfaceRealization: return Icon::Realization;
    case ElementKind::Dependency: return Icon::Dependency;
    case ElementKind::Actor: return Icon::Actor;
    case ElementKind::UseCase: return Icon::UseCase;
    case ElementKind::ExtensionPoint: return Icon::ExtensionPoint;
    case ElementKind::Include: return Icon::Include;
    case ElementKind::Extend: return Icon::Extend;
    case ElementKind::StateMachine: return Icon::StateMachine;
    case ElementKind::Region: return Icon::Region;
    case ElementKind::State: return Icon::State;
    case ElementKind::FinalState: return Icon::Final;
    case ElementKind::Pseudostate: return pseudostateIcon(element.as<PseudostateData>().kind);
    case ElementKind::Transition: return Icon::Transition;
    case ElementKind::Activity: return Icon::Activity;
    case ElementKind::Action: return Icon::Action;
    case ElementKind::CallOperationAction: return Icon::CallAction;
    case ElementKind::ObjectNode: return Icon::ObjectNode;
    case ElementKind::ActivityParameterNode: return Icon::ParameterNode;
    case ElementKind::InitialNode: return Icon::Initial;
    case ElementKind::ActivityFinalNode: return Icon::Final;
    case ElementKind::FlowFinalNode: return Icon::CrossedCircle;
    case ElementKind::DecisionNode: return Icon::Decision;
    case ElementKind::MergeNode: return Icon::Merge;
    case ElementKind::ForkNode: return Icon::Fork;
    case ElementKind::JoinNode: return Icon::Join;
    case ElementKind::ActivityPartition: return Icon::Partition;
    case ElementKind::ControlFlow: return Icon::Transition;
    case ElementKind::ObjectFlow: return Icon::ObjectFlow;
    case ElementKind::Interaction: return Icon::Interaction;
    case ElementKind::Lifeline: return Icon::Lifeline;
    case ElementKind::Message: return messageIcon(element.as<MessageData>());
    case ElementKind::MessageOccurrence: return Icon::Occurrence;
    case ElementKind::ExecutionSpecification: return Icon::Execution;
    case ElementKind::DestructionOccurrence: return Icon::Destruction;
    case ElementKind::CombinedFragment: return fragmentIcon(element.as<CombinedFragmentData>().interactionOperator);
    case ElementKind::InteractionOperand: return Icon::Operand;
    case ElementKind::InteractionUse: return Icon::InteractionUse;
    }
    return Icon::None;
}

Icon iconFor(DiagramKind kind) {
    switch (kind) {
    case DiagramKind::Class: return Icon::ClassDiagram;
    case DiagramKind::UseCase: return Icon::UseCaseDiagram;
    case DiagramKind::StateMachine: return Icon::StateMachine;
    case DiagramKind::Activity: return Icon::Activity;
    case DiagramKind::Sequence: return Icon::Interaction;
    }
    return Icon::None;
}

Icon iconForTool(std::string_view toolId) {
    static constexpr std::pair<std::string_view, Icon> kTools[] = {
        {"", Icon::Select},
        {"class.class", Icon::Class},
        {"class.interface", Icon::Interface},
        {"class.enumeration", Icon::Enumeration},
        {"class.datatype", Icon::DataType},
        {"class.signal", Icon::Signal},
        {"class.package", Icon::Package},
        {"class.comment", Icon::Comment},
        {"class.association", Icon::Association},
        {"class.aggregation", Icon::Aggregation},
        {"class.composition", Icon::Composition},
        {"class.generalization", Icon::Generalization},
        {"class.realization", Icon::Realization},
        {"class.dependency", Icon::Dependency},
        {"class.anchor", Icon::Anchor},
        {"usecase.actor", Icon::Actor},
        {"usecase.usecase", Icon::UseCase},
        {"usecase.subject", Icon::Subject},
        {"usecase.association", Icon::Association},
        {"usecase.include", Icon::Include},
        {"usecase.extend", Icon::Extend},
        {"usecase.generalization", Icon::Generalization},
        {"state.state", Icon::State},
        {"state.region", Icon::Region},
        {"state.final", Icon::Final},
        {"state.initial", Icon::Initial},
        {"state.choice", Icon::Choice},
        {"state.junction", Icon::Junction},
        {"state.fork", Icon::Fork},
        {"state.join", Icon::Join},
        {"state.shallow_history", Icon::ShallowHistory},
        {"state.deep_history", Icon::DeepHistory},
        {"state.entry_point", Icon::EntryPoint},
        {"state.exit_point", Icon::CrossedCircle},
        {"state.terminate", Icon::Terminate},
        {"state.transition", Icon::Transition},
        {"activity.action", Icon::Action},
        {"activity.call", Icon::CallAction},
        {"activity.object", Icon::ObjectNode},
        {"activity.parameter", Icon::ParameterNode},
        {"activity.initial", Icon::Initial},
        {"activity.final", Icon::Final},
        {"activity.flow_final", Icon::CrossedCircle},
        {"activity.decision", Icon::Decision},
        {"activity.merge", Icon::Merge},
        {"activity.fork", Icon::Fork},
        {"activity.join", Icon::Join},
        {"activity.partition", Icon::Partition},
        {"activity.control_flow", Icon::Transition},
        {"activity.object_flow", Icon::ObjectFlow},
        {"sequence.lifeline", Icon::Lifeline},
        {"sequence.execution", Icon::Execution},
        {"sequence.destruction", Icon::Destruction},
        {"sequence.alt", Icon::Alt},
        {"sequence.opt", Icon::Opt},
        {"sequence.loop", Icon::Loop},
        {"sequence.par", Icon::Par},
        {"sequence.break", Icon::Break},
        {"sequence.use", Icon::InteractionUse},
        {"sequence.sync", Icon::SyncMessage},
        {"sequence.async", Icon::AsyncMessage},
        {"sequence.signal", Icon::SignalMessage},
        {"sequence.reply", Icon::ReplyMessage},
        {"sequence.create", Icon::CreateMessage},
        {"sequence.delete", Icon::DeleteMessage},
        {"sequence.lost", Icon::LostMessage},
        {"sequence.found", Icon::FoundMessage},
    };
    const auto* tool = std::ranges::find(kTools, toolId, &std::pair<std::string_view, Icon>::first);
    return tool == std::ranges::end(kTools) ? Icon::None : tool->second;
}

std::string iconLabel(std::string_view text) {
    const float wanted = ImGui::GetFontSize() * 1.6f;
    const auto spaces = static_cast<std::size_t>(std::ceil(wanted / ImGui::CalcTextSize(" ").x));
    return std::string(spaces, ' ').append(text);
}

void iconAt(Icon icon, ImVec2 text, ImU32 color) {
    const float height = ImGui::GetFontSize();
    const float size = std::round(height * 1.2f);
    drawIcon(*ImGui::GetWindowDrawList(), icon,
             {std::floor(text.x), std::floor(text.y + (height - size) / 2.0f)}, size, color);
}

void itemIcon(Icon icon, ImU32 color) {
    const ImVec2 corner = ImGui::GetItemRectMin();
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    iconAt(icon, {corner.x + padding.x, corner.y + padding.y}, color);
}

bool iconMenuItem(Icon icon, const std::string& text) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool chosen = ImGui::MenuItem((iconLabel(text) + "###" + text).c_str());
    iconAt(icon, at, ImGui::GetColorU32(ImGuiCol_Text));
    return chosen;
}

} // namespace kuml
