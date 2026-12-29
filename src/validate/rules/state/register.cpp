// The rules for state machines: PLAN.md chapter 5, UML 2.5.1 clause 14.
//
// The model may be damaged in any way: ends can be empty, missing or of a wrong
// kind, and elements can have an unusual owner. Empty ends are reported by SM-07,
// ends that no longer exist by REF-01; all other rules skip them.

#include "core/command/model_edits.h"
#include "validate/rule.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

namespace {

using Ids = std::vector<ElementId>;
using Args = std::vector<std::pair<std::string, std::string>>;

// --- The model ---------------------------------------------------------------------

bool isVertex(const Element* element) {
    return element && (element->kind == ElementKind::State || element->kind == ElementKind::FinalState ||
                       element->kind == ElementKind::Pseudostate);
}

bool isPseudostate(const Element* element, PseudostateKind kind) {
    const auto* data = element ? element->tryAs<PseudostateData>() : nullptr;
    return data && data->kind == kind;
}

const Element* machineOf(const Project& project, const Element* element) {
    while (element && element->kind != ElementKind::StateMachine)
        element = project.find(element->owner);
    return element;
}

// Unnamed elements are shown by their id.
std::string label(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element && !element->name.empty() ? element->name : "#" + std::to_string(id.value);
}

// Pseudostates rarely have a name, so messages tell where they are: the name of
// the nearest state or state machine around them.
std::string placeOf(const Project& project, const Element& element) {
    for (const Element* e = project.find(element.owner); e; e = project.find(e->owner))
        if ((e->kind == ElementKind::State || e->kind == ElementKind::StateMachine) && !e->name.empty())
            return e->name;
    return label(project, element.id);
}

bool hasCondition(const TransitionData& t) { return !t.guard.empty() || !t.triggers.empty(); }

void clearCondition(Transaction& tx, ElementId id) {
    auto& data = tx.edit(id).as<TransitionData>();
    data.guard.clear();
    data.triggers.clear();
}

const TransitionData* transitionOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->tryAs<TransitionData>() : nullptr;
}

// The transitions at every vertex.
struct Connections {
    std::map<ElementId, Ids> incoming, outgoing;

    explicit Connections(const Project& project) {
        for (const auto& [id, element] : project.elements())
            if (const auto* t = element.tryAs<TransitionData>()) {
                outgoing[t->source].push_back(id);
                incoming[t->target].push_back(id);
            }
    }
    static const Ids& at(const std::map<ElementId, Ids>& side, ElementId vertex) {
        static const Ids none;
        const auto it = side.find(vertex);
        return it == side.end() ? none : it->second;
    }
};

// --- Common parts of the rules ---------------------------------------------------------

class StateRule : public Rule {
public:
    StateRule(const char* id, const char* reference, Severity severity = Severity::Error)
        : id_(id), reference_(reference), severity_(severity) {}

    std::string id() const override { return id_; }
    std::string titleKey() const override { return key("title"); }
    std::string reference() const override { return reference_; }
    Severity defaultSeverity() const override { return severity_; }

protected:
    std::string key(const char* name) const { return "rule_state." + id_ + '.' + name; }
    Diagnostic report(const char* message, Args args, Ids elements) const {
        Diagnostic d;
        d.ruleId = id_;
        d.messageKey = key(message);
        d.args = std::move(args);
        d.elements = std::move(elements);
        return d;
    }

private:
    std::string id_;
    std::string reference_;
    Severity severity_;
};

// --- SM-01 -------------------------------------------------------------------------------

Ids initialsOf(const Project& project, const Element& region) {
    Ids initials;
    for (const ElementId child : region.children)
        if (isPseudostate(project.find(child), PseudostateKind::Initial))
            initials.push_back(child);
    return initials;
}

class SingleInitial : public StateRule {
public:
    SingleInitial() : StateRule("SM-01", "14.5.8") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Connections connections(project);
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != ElementKind::Region)
                continue;
            Ids initials = initialsOf(project, element);
            if (initials.size() < 2)
                continue;
            Diagnostic d = report(
                "message", {{"state", placeOf(project, element)}, {"count", std::to_string(initials.size())}}, {});
            if (!unused(project, connections, element).empty())
                d.fix = [region = id](Transaction& tx) {
                    const Element* current = tx.project().find(region);
                    if (!current)
                        return;
                    const Ids surplus = unused(tx.project(), Connections(tx.project()), *current);
                    eraseElements(tx, {surplus.begin(), surplus.end()});
                };
            std::rotate(initials.begin(), initials.begin() + 1, initials.end()); // the second one is too many
            d.elements = std::move(initials);
            out.push_back(std::move(d));
        }
    }

private:
    // Those without any transition can go, as long as one remains.
    static Ids unused(const Project& project, const Connections& connections, const Element& region) {
        Ids initials = initialsOf(project, region);
        if (initials.size() < 2)
            return {};
        Ids result;
        for (const ElementId id : initials)
            if (Connections::at(connections.outgoing, id).empty() && Connections::at(connections.incoming, id).empty())
                result.push_back(id);
        if (result.size() == initials.size())
            result.erase(result.begin());
        return result;
    }
};

// --- SM-02 -------------------------------------------------------------------------------

class InitialTransition : public StateRule {
public:
    InitialTransition() : StateRule("SM-02", "14.5.6") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Connections connections(project);
        for (const auto& [id, element] : project.elements()) {
            if (!isPseudostate(&element, PseudostateKind::Initial))
                continue;
            const Ids& outgoing = Connections::at(connections.outgoing, id);
            const std::string place = placeOf(project, element);
            if (outgoing.size() > 1) {
                Ids elements{id};
                elements.insert(elements.end(), outgoing.begin(), outgoing.end());
                out.push_back(report("too_many", {{"state", place}, {"count", std::to_string(outgoing.size())}},
                                     std::move(elements)));
            }
            for (const ElementId transition : outgoing) {
                if (!hasCondition(*transitionOf(project, transition)))
                    continue;
                Diagnostic d = report("condition", {{"state", place}}, {transition, id});
                d.fix = [transition](Transaction& tx) {
                    const TransitionData* t = transitionOf(tx.project(), transition);
                    if (t && hasCondition(*t) && isPseudostate(tx.project().find(t->source), PseudostateKind::Initial))
                        clearCondition(tx, transition);
                };
                out.push_back(std::move(d));
            }
        }
    }
};

// --- SM-03 -------------------------------------------------------------------------------

class FinalWithoutOutgoing : public StateRule {
public:
    FinalWithoutOutgoing() : StateRule("SM-03", "14.5.2") {}

    // No fix: the transition may be superfluous or drawn the wrong way round.
    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto* t = element.tryAs<TransitionData>();
            const Element* source = t ? project.find(t->source) : nullptr;
            if (source && source->kind == ElementKind::FinalState)
                out.push_back(report("message", {{"state", placeOf(project, *source)}}, {id, source->id}));
        }
    }
};

// --- SM-04 and SM-06 -----------------------------------------------------------------------

class ForkAndJoin : public StateRule {
public:
    ForkAndJoin() : StateRule("SM-04", "14.5.6") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Connections connections(project);
        for (const auto& [id, element] : project.elements()) {
            const bool fork = isPseudostate(&element, PseudostateKind::Fork);
            if (!fork && !isPseudostate(&element, PseudostateKind::Join))
                continue;
            const std::size_t in = Connections::at(connections.incoming, id).size();
            const std::size_t outside = Connections::at(connections.outgoing, id).size();
            if (fork ? in != 1 || outside < 2 : in < 2 || outside != 1)
                out.push_back(report(fork ? "fork" : "join",
                                     {{"state", placeOf(project, element)},
                                      {"incoming", std::to_string(in)},
                                      {"outgoing", std::to_string(outside)}},
                                     {id}));
        }
    }
};

class ChoiceAndJunction : public StateRule {
public:
    ChoiceAndJunction() : StateRule("SM-06", "14.5.6") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Connections connections(project);
        for (const auto& [id, element] : project.elements()) {
            const bool choice = isPseudostate(&element, PseudostateKind::Choice);
            if (!choice && !isPseudostate(&element, PseudostateKind::Junction))
                continue;
            if (Connections::at(connections.incoming, id).empty() || Connections::at(connections.outgoing, id).empty())
                out.push_back(report(choice ? "choice" : "junction", {{"state", placeOf(project, element)}}, {id}));
        }
    }
};

// --- SM-05 -------------------------------------------------------------------------------

class ForkAndJoinSegments : public StateRule {
public:
    ForkAndJoinSegments() : StateRule("SM-05", "14.5.11") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const ElementId bar = barOf(project, id);
            if (!bar)
                continue;
            const Element& pseudostate = project.get(bar);
            const bool fork = isPseudostate(&pseudostate, PseudostateKind::Fork);
            Diagnostic d = report(fork ? "fork" : "join", {{"state", placeOf(project, pseudostate)}}, {id, bar});
            d.fix = [transition = id](Transaction& tx) {
                if (barOf(tx.project(), transition))
                    clearCondition(tx, transition);
            };
            out.push_back(std::move(d));
        }
    }

private:
    // The fork or join that forbids the guard or trigger of this transition.
    static ElementId barOf(const Project& project, ElementId transition) {
        const TransitionData* t = transitionOf(project, transition);
        if (!t || !hasCondition(*t))
            return {};
        if (isPseudostate(project.find(t->source), PseudostateKind::Fork))
            return t->source;
        return isPseudostate(project.find(t->target), PseudostateKind::Join) ? t->target : ElementId{};
    }
};

// --- SM-07 -------------------------------------------------------------------------------

class SameStateMachine : public StateRule {
public:
    SameStateMachine() : StateRule("SM-07", "14.5.11") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto* t = element.tryAs<TransitionData>();
            if (!t)
                continue;
            const Element* source = project.find(t->source);
            const Element* target = project.find(t->target);
            if ((t->source && !source) || (t->target && !target))
                continue; // REF-01
            if (!isVertex(source) || !isVertex(target)) {
                const Element* machine = machineOf(project, &element);
                out.push_back(
                    report("no_end", {{"state", machine ? label(project, machine->id) : label(project, id)}}, {id}));
                continue;
            }
            const Element* from = machineOf(project, source);
            const Args ends{{"source", label(project, source->id)}, {"target", label(project, target->id)}};
            if (!from || from != machineOf(project, target)) {
                out.push_back(report("message", ends, {id, source->id, target->id}));
            } else if (from != machineOf(project, &element)) {
                Diagnostic d = report("owner", ends, {id});
                if (homeOf(project, id))
                    d.fix = [transition = id](Transaction& tx) {
                        if (const ElementId region = homeOf(tx.project(), transition))
                            tx.move(transition, region);
                    };
                out.push_back(std::move(d));
            }
        }
    }

private:
    // The region of its source, if only the transition itself is misplaced.
    static ElementId homeOf(const Project& project, ElementId transition) {
        const TransitionData* t = transitionOf(project, transition);
        const Element* source = t ? project.find(t->source) : nullptr;
        const Element* machine = machineOf(project, source);
        if (!machine || machine != machineOf(project, project.find(t->target)) ||
            machine == machineOf(project, project.find(transition)))
            return {};
        for (const Element* e = source; e && e != machine; e = project.find(e->owner))
            if (e->kind == ElementKind::Region)
                return e->id;
        return {};
    }
};

// --- SM-08 -------------------------------------------------------------------------------

class InternalTransition : public StateRule {
public:
    InternalTransition() : StateRule("SM-08", "14.5.11") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            if (!wrong(project, id))
                continue;
            const TransitionData& t = element.as<TransitionData>();
            Diagnostic d = report("message",
                                  {{"source", label(project, t.source)}, {"target", label(project, t.target)}},
                                  {id, t.source, t.target});
            d.fix = [transition = id](Transaction& tx) {
                if (wrong(tx.project(), transition))
                    tx.edit(transition).as<TransitionData>().kind = TransitionKind::External;
            };
            out.push_back(std::move(d));
        }
    }

private:
    static bool wrong(const Project& project, ElementId transition) {
        const TransitionData* t = transitionOf(project, transition);
        if (!t || t->kind != TransitionKind::Internal)
            return false;
        const Element* source = project.find(t->source);
        if (!isVertex(source) || !isVertex(project.find(t->target)))
            return false; // SM-07 or REF-01
        return t->source != t->target || source->kind == ElementKind::Pseudostate;
    }
};

// --- SM-09 -------------------------------------------------------------------------------

// Follows the transitions from the initial pseudostates. In doubt a state counts
// as reachable, so that every warning is justified.
class Reachable : public StateRule {
public:
    Reachable() : StateRule("SM-09", "", Severity::Warning) {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Connections connections(project);
        std::set<ElementId> reached;
        Ids open;
        const auto reach = [&](ElementId id) {
            if (reached.insert(id).second)
                open.push_back(id);
        };
        const auto startRegion = [&](const Element& region) {
            const Ids initials = initialsOf(project, region);
            // What happens without an initial pseudostate is not defined
            // (14.2.3.2): execution may begin anywhere in the region.
            for (const ElementId id : initials.empty() ? region.children : initials)
                if (isVertex(project.find(id)))
                    reach(id);
        };
        const auto startRegionsOf = [&](const Element& owner) {
            for (const ElementId id : owner.children)
                if (const Element* child = project.find(id); child && child->kind == ElementKind::Region)
                    startRegion(*child);
        };

        for (const auto& [id, element] : project.elements())
            if (element.kind == ElementKind::StateMachine) {
                startRegionsOf(element);
                for (const ElementId child : element.children) // entry points
                    if (isPseudostate(project.find(child), PseudostateKind::EntryPoint))
                        reach(child);
            }
        while (!open.empty()) {
            const ElementId id = open.back();
            open.pop_back();
            const Element& vertex = project.get(id);
            if (vertex.kind == ElementKind::State)
                startRegionsOf(vertex);
            // Whoever is inside a state is also in that state.
            for (const Element* e = project.find(vertex.owner); e && e->kind != ElementKind::StateMachine;
                 e = project.find(e->owner))
                if (e->kind == ElementKind::State)
                    reach(e->id);
            for (const ElementId transition : Connections::at(connections.outgoing, id))
                if (const ElementId target = transitionOf(project, transition)->target; isVertex(project.find(target)))
                    reach(target);
        }

        for (const auto& [id, element] : project.elements()) {
            if ((element.kind != ElementKind::State && element.kind != ElementKind::FinalState) ||
                reached.contains(id) || !machineOf(project, &element))
                continue;
            // The contents of an unreachable state are no news.
            bool nested = false;
            for (const Element* e = project.find(element.owner); e; e = project.find(e->owner))
                nested |= e->kind == ElementKind::State && !reached.contains(e->id);
            if (!nested)
                out.push_back(element.kind == ElementKind::State
                                  ? report("message", {{"state", label(project, id)}}, {id})
                                  : report("final", {{"state", placeOf(project, element)}}, {id}));
        }
    }
};

} // namespace

void registerStateRules(RuleRegistry& registry) {
    registry.add(std::make_unique<SingleInitial>());
    registry.add(std::make_unique<InitialTransition>());
    registry.add(std::make_unique<FinalWithoutOutgoing>());
    registry.add(std::make_unique<ForkAndJoin>());
    registry.add(std::make_unique<ForkAndJoinSegments>());
    registry.add(std::make_unique<ChoiceAndJunction>());
    registry.add(std::make_unique<SameStateMachine>());
    registry.add(std::make_unique<InternalTransition>());
    registry.add(std::make_unique<Reachable>());
}

} // namespace kuml
