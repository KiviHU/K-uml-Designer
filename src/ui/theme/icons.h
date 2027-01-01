#pragma once

// Small pictures of elements, relationships and diagrams. They are drawn from
// lines, so they are sharp at every size and follow the colours of the theme.

#include "core/project.h"

#include <imgui.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace kuml {

enum class Icon : std::uint8_t {
    None, Select,
    // Structure
    Package, Class, Interface, DataType, PrimitiveType, Enumeration, Signal, Comment,
    Property, Operation, Parameter, Literal,
    Association, Aggregation, Composition, Generalization, Realization, Dependency, Anchor,
    // Use cases
    Actor, UseCase, Subject, ExtensionPoint, Include, Extend,
    // State machines
    Region, State, Final, Initial, Choice, Junction, Fork, Join, ShallowHistory, DeepHistory,
    EntryPoint, CrossedCircle, Terminate, Transition,
    // Activities
    Action, CallAction, ObjectNode, ParameterNode, Decision, Merge, Partition, ObjectFlow,
    // Interactions
    Lifeline, Execution, Destruction, Occurrence, Alt, Opt, Loop, Par, Break, Operand, InteractionUse,
    SyncMessage, AsyncMessage, SignalMessage, ReplyMessage, CreateMessage, DeleteMessage, LostMessage, FoundMessage,
    // Diagrams and the behaviours they show
    ClassDiagram, UseCaseDiagram, StateMachine, Activity, Interaction,
};
inline constexpr int kIconCount = static_cast<int>(Icon::Interaction) + 1;

Icon iconFor(const Project& project, const Element& element);
Icon iconFor(DiagramKind kind);
Icon iconForTool(std::string_view toolId); // None for an unknown tool

// Draws into a square with sides of `size`.
void drawIcon(ImDrawList& list, Icon icon, ImVec2 topLeft, float size, ImU32 color);

// An icon in front of the text of a widget: give the widget iconLabel(text),
// then call itemIcon() right after it. The icon is a little higher than the text.
std::string iconLabel(std::string_view text);
void itemIcon(Icon icon, ImU32 color);          // after a button
void iconAt(Icon icon, ImVec2 text, ImU32 color); // `text`: where the text of the widget starts
bool iconMenuItem(Icon icon, const std::string& text);

} // namespace kuml
