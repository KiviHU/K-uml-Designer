#include "ui/panels/navigation.h"

#include "core/command/model_edits.h"
#include "core/model/fields.h"
#include "core/query/query.h"
#include "i18n/translator.h"
#include "ui/panels/edit_actions.h"
#include "ui/panels/selecting.h"
#include "ui/theme/icons.h"

#include <imgui.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace kuml {

namespace {

struct NavigationState {
    const AppContext* owner = nullptr;
    const Element* project = nullptr; // the root package, which only a new project replaces
    std::vector<DiagramId> back;
    std::vector<DiagramId> forward;
    std::optional<Deletion> deletion;
    bool dialogOpen = false;
    int drawnFrame = -1;
};

// There is one AppContext in the program. The history and the pending deletion
// live here, and are forgotten when it gets another project.
NavigationState& stateOf(const AppContext& context) {
    static NavigationState state;
    const Element* root = context.project.find(context.project.root());
    if (state.owner != &context || state.project != root)
        state = {&context, root, {}, {}, {}, false, -1};
    return state;
}

template <class T>
void addOnce(std::vector<T>& list, T value) {
    if (std::ranges::find(list, value) == list.end())
        list.push_back(value);
}

bool exists(const AppContext& context, DiagramId diagram) { return context.project.find(diagram) != nullptr; }

// The nearest diagram of `list` that still exists and is not the active one.
bool canGo(const AppContext& context, const std::vector<DiagramId>& list) {
    return std::ranges::any_of(
        list, [&](DiagramId id) { return id != context.selection.diagram && exists(context, id); });
}

void go(AppContext& context, std::vector<DiagramId>& from, std::vector<DiagramId>& to) {
    while (!from.empty()) {
        const DiagramId target = from.back();
        from.pop_back();
        if (target == context.selection.diagram || !exists(context, target))
            continue;
        if (exists(context, context.selection.diagram))
            to.push_back(context.selection.diagram);
        context.selection.clear();
        context.selection.diagram = target;
        return;
    }
}

// --- Links ---------------------------------------------------------------------

void addLink(const Project& project, std::vector<Link>& links, ElementId target) {
    const Element* element = project.find(target);
    if (!element || element->kind == ElementKind::PrimitiveType)
        return;
    bool shown = false;
    if (isBehavior(element->kind))
        for (const auto& [id, diagram] : project.diagrams())
            if (diagram.context == target) {
                addOnce(links, Link{target, id});
                shown = true;
            }
    if (!shown)
        addOnce(links, Link{target, {}});
}

// Behaviors that are of this class, or elaborate this use case or operation.
void addBehaviors(const Project& project, std::vector<Link>& links, ElementId element) {
    for (const auto& [id, other] : project.elements())
        if (const auto* behavior = other.tryAs<BehaviorData>())
            if (behavior->context == element || behavior->specifies == element)
                addLink(project, links, id);
}

// --- Usages --------------------------------------------------------------------

// The element the user sees in place of an internal one.
ElementId visible(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    if (!element)
        return {};
    switch (element->kind) {
    case ElementKind::MessageOccurrence: case ElementKind::DestructionOccurrence:
        return element->as<OccurrenceData>().message;
    case ElementKind::Property: {
        const Element* owner = project.find(element->owner);
        if (owner && owner->kind == ElementKind::Interaction)
            for (const auto& [otherId, other] : project.elements())
                if (const auto* line = other.tryAs<LifelineData>(); line && line->represents == id)
                    return otherId;
        return owner && owner->kind == ElementKind::Association ? owner->id : id;
    }
    default:
        return id;
    }
}

// Parts that are not worth listing on their own when their owner is erased.
bool isInternal(const Project& project, const Element& element) {
    switch (element.kind) {
    case ElementKind::MessageOccurrence: case ElementKind::DestructionOccurrence:
    case ElementKind::Region: case ElementKind::Parameter: case ElementKind::InteractionOperand:
        return true;
    case ElementKind::Property: return visible(project, element.id) != element.id;
    default: return false;
    }
}

std::string label(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    if (!element)
        return {};
    std::string name = element->name.empty() ? displayName(project, id) : qualifiedName(project, id);
    return name.empty() ? typeName(element->kind) : typeName(element->kind) + " " + name;
}

std::string label(const Project& project, DiagramId id) {
    const Diagram* diagram = project.find(id);
    if (!diagram)
        return {};
    const std::string type = typeName(diagram->kind);
    return diagram->name.empty() ? type : diagram->name + " (" + type + ")";
}

bool menuEntry(const std::string& text, std::uint64_t id) {
    return ImGui::MenuItem((text + "###" + std::to_string(id)).c_str());
}

} // namespace

std::vector<Link> linkedTargets(const Project& project, ElementId id) {
    std::vector<Link> links;
    const Element* element = project.find(id);
    if (!element)
        return links;
    const auto add = [&](ElementId target) { addLink(project, links, target); };
    switch (element->kind) {
    case ElementKind::Lifeline: add(lifelineClass(project, id)); break;
    case ElementKind::Message: add(element->as<MessageData>().signature); break;
    case ElementKind::CallOperationAction: add(element->as<ActionData>().operation); break;
    case ElementKind::Transition:
        for (const Trigger& trigger : element->as<TransitionData>().triggers)
            add(trigger.event);
        break;
    case ElementKind::State: add(element->as<StateData>().submachine); break;
    case ElementKind::InteractionUse: add(element->as<InteractionUseData>().refersTo); break;
    case ElementKind::ActivityPartition: add(element->as<PartitionData>().represents); break;
    case ElementKind::Property: add(element->as<PropertyData>().type); break;
    case ElementKind::Parameter: add(element->as<ParameterData>().type); break;
    case ElementKind::ObjectNode: case ElementKind::ActivityParameterNode:
        add(element->as<ObjectNodeData>().type);
        break;
    case ElementKind::UseCase:
        addBehaviors(project, links, id);
        for (const ElementId subject : element->as<UseCaseData>().subjects)
            add(subject);
        break;
    case ElementKind::StateMachine: case ElementKind::Activity: case ElementKind::Interaction:
        add(id); // its own diagrams
        add(element->as<BehaviorData>().context);
        add(element->as<BehaviorData>().specifies);
        break;
    case ElementKind::Operation: addBehaviors(project, links, id); break;
    default:
        if (isClassifier(element->kind))
            addBehaviors(project, links, id);
        for (const auto& [diagramId, diagram] : project.diagrams())
            if (diagram.context == id)
                addOnce(links, Link{id, diagramId});
        break;
    }
    return links;
}

void followLink(AppContext& context, const Link& link) {
    if (context.project.find(link.diagram))
        selectDiagram(context, link.diagram);
    else
        revealElement(context, link.element);
}

std::vector<ElementId> usingElements(const Project& project, ElementId element) {
    std::vector<ElementId> users;
    for (const ElementId id : findUsages(project, element).elements)
        if (const ElementId user = visible(project, id); project.find(user) && user != element)
            addOnce(users, user);
    return users;
}

void linkMenu(AppContext& context, ElementId element, std::function<void()>& action) {
    const Project& project = context.project;
    if (!project.find(element) || element == project.root())
        return;

    const std::vector<Link> links = linkedTargets(project, element);
    const auto follow = [&](const Link& link) { action = [&context, link] { followLink(context, link); }; };
    if (links.size() == 1) {
        if (ImGui::MenuItem(tr("navigation.go_to")))
            follow(links.front());
    } else if (!links.empty() && ImGui::BeginMenu(tr("navigation.go_to"))) {
        for (const Link& link : links)
            if (menuEntry(link.diagram ? label(project, link.diagram) : label(project, link.element),
                          link.diagram ? link.diagram.value : link.element.value))
                follow(link);
        ImGui::EndMenu();
    }

    if (!ImGui::BeginMenu(tr("navigation.usages")))
        return;
    const std::vector<ElementId> users = usingElements(project, element);
    const std::vector<DiagramId> diagrams = findUsages(project, element).diagrams;
    if (users.empty() && diagrams.empty())
        ImGui::MenuItem(tr("navigation.no_usages"), nullptr, false, false);
    for (const ElementId user : users)
        if (menuEntry(label(project, user), user.value))
            action = [&context, user] { revealElement(context, user); };
    if (!users.empty() && !diagrams.empty())
        ImGui::Separator();
    for (const DiagramId diagram : diagrams)
        if (menuEntry(label(project, diagram), diagram.value))
            action = [&context, diagram, element] {
                selectDiagram(context, diagram);
                selectElement(context, element);
                if (!context.selection.views.empty())
                    context.canvases[diagram].reveal(context.selection.views);
            };
    ImGui::EndMenu();
}

void newLinkedDiagramMenu(AppContext& context, ElementId element, std::function<void()>& action) {
    const Element* e = context.project.find(element);
    if (!e || (e->kind != ElementKind::Class && e->kind != ElementKind::UseCase))
        return;
    if (!ImGui::BeginMenu(tr("navigation.new_diagram")))
        return;
    for (const DiagramKind kind : {DiagramKind::StateMachine, DiagramKind::Activity, DiagramKind::Sequence})
        if (iconMenuItem(iconFor(kind), typeName(kind)))
            action = [&context, kind, element] { createDiagram(context, kind, element); };
    ImGui::EndMenu();
}

void recordVisit(AppContext& context, DiagramId next) {
    NavigationState& state = stateOf(context);
    const DiagramId current = context.selection.diagram;
    if (current == next || !exists(context, current))
        return;
    state.back.push_back(current);
    state.forward.clear();
}

bool canGoBack(const AppContext& context) { return canGo(context, stateOf(context).back); }
bool canGoForward(const AppContext& context) { return canGo(context, stateOf(context).forward); }

void goBack(AppContext& context) {
    NavigationState& state = stateOf(context);
    go(context, state.back, state.forward);
}

void goForward(AppContext& context) {
    NavigationState& state = stateOf(context);
    go(context, state.forward, state.back);
}

DeletionEffects deletionEffects(const Project& project, const std::set<ElementId>& elements, DiagramId current) {
    DeletionEffects effects;
    const std::set<ElementId> erased = elementsErasedWith(project, elements);
    for (const ElementId id : erased)
        if (!elements.contains(id) && !isInternal(project, project.get(id)))
            effects.erased.push_back(id);

    for (const auto& [id, element] : project.elements()) {
        // Being listed in a swimlane is not a use of a node.
        if (erased.contains(id) || element.kind == ElementKind::ActivityPartition)
            continue;
        bool refers = false;
        visitReferences(element, [&](const char*, ElementId target) { refers |= erased.contains(target); });
        if (const ElementId user = visible(project, id); refers && project.find(user) && !erased.contains(user))
            addOnce(effects.users, user);
    }

    const auto shows = [&](const auto& views) {
        return std::ranges::any_of(views, [&](const auto& view) { return erased.contains(view.second.element); });
    };
    for (const auto& [id, diagram] : project.diagrams()) {
        if (erased.contains(diagram.context))
            effects.lost.push_back(id);
        else if (id != current && (shows(diagram.nodes) || shows(diagram.edges)))
            effects.changed.push_back(id);
    }
    return effects;
}

void askBeforeDeleting(AppContext& context, Deletion deletion) {
    NavigationState& state = stateOf(context);
    state.deletion = std::move(deletion);
    state.dialogOpen = false;
}

bool isDeletionPending(const AppContext& context) { return stateOf(context).deletion.has_value(); }

void answerDeletion(AppContext& context, bool erase) {
    NavigationState& state = stateOf(context);
    if (const auto deletion = std::exchange(state.deletion, std::nullopt); deletion && erase)
        eraseNow(context, *deletion);
}

void drawDeletionDialog(AppContext& context) {
    NavigationState& state = stateOf(context);
    if (!state.deletion || state.drawnFrame == ImGui::GetFrameCount())
        return;
    state.drawnFrame = ImGui::GetFrameCount();

    // A window of its own, so that the dialog does not depend on the panel that
    // happens to draw it.
    ImGui::SetNextWindowSize({1, 1});
    ImGui::Begin("##deletion_host", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
    const std::string title = std::string(tr("navigation.delete.title")) + "###confirm_deletion";
    if (!state.dialogOpen) {
        ImGui::OpenPopup(title.c_str());
        state.dialogOpen = true;
    }
    std::optional<bool> answer;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings |
                                                           ImGuiWindowFlags_AlwaysAutoResize)) {
        const Project& project = context.project;
        const DeletionEffects effects =
            deletionEffects(project, state.deletion->elements, state.deletion->diagram);
        const float line = ImGui::GetTextLineHeightWithSpacing();
        const ImVec2 size{ImGui::GetFontSize() * 28.0f, line * 12.0f};
        if (ImGui::BeginChild("effects", size, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
            const auto section = [&](const char* key, const auto& ids) {
                if (ids.empty())
                    return;
                ImGui::SeparatorText(tr(key));
                for (const auto id : ids)
                    ImGui::BulletText("%s", label(project, id).c_str());
            };
            section("navigation.delete.erased", effects.erased);
            section("navigation.delete.users", effects.users);
            section("navigation.delete.lost", effects.lost);
            section("navigation.delete.changed", effects.changed);
        }
        ImGui::EndChild();
        if (ImGui::Button(tr("edit.delete")))
            answer = true;
        ImGui::SameLine();
        if (ImGui::Button(tr("navigation.cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            answer = false;
        if (answer)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    } else {
        answer = false; // closed by something else
    }
    ImGui::End();
    if (answer)
        answerDeletion(context, *answer);
}

} // namespace kuml
