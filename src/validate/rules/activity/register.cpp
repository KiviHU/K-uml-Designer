// The rules for activities: PLAN.md chapter 5, UML 2.5.1 clause 15.
//
// The model may be damaged in any way: ends can be empty, missing or of a wrong
// kind, and elements can have an unusual owner. Ends that are no activity nodes
// are reported by ACT-06, ends that no longer exist by REF-01.

#include "validate/rule.h"
#include "validate/rules/activity/activity_edits.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

using namespace activity;

namespace {

using K = ElementKind;
using Ids = std::vector<ElementId>;
using Args = std::vector<std::pair<std::string, std::string>>;

// Unnamed elements are shown by their id.
std::string label(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    if (element && element->name.empty() && element->kind == K::CallOperationAction)
        if (const Element* operation = project.find(element->as<ActionData>().operation);
            operation && !operation->name.empty())
            return operation->name;
    return element && !element->name.empty() ? element->name : "#" + std::to_string(id.value);
}

// Control nodes rarely have a name, so messages tell in which activity they are.
std::string placeOf(const Project& project, ElementId id) {
    const ElementId activity = activityOf(project, id);
    return label(project, activity ? activity : id);
}

Ids with(ElementId first, const Ids& others) {
    Ids result{first};
    result.insert(result.end(), others.begin(), others.end());
    return result;
}

class ActivityRule : public Rule {
public:
    ActivityRule(const char* id, const char* reference, Severity severity = Severity::Error)
        : id_(id), reference_(reference), severity_(severity) {}

    std::string id() const override { return id_; }
    std::string titleKey() const override { return key("title"); }
    std::string reference() const override { return reference_; }
    Severity defaultSeverity() const override { return severity_; }

protected:
    std::string key(const char* name) const { return "rule_activity." + id_ + '.' + name; }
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

// --- ACT-01 ------------------------------------------------------------------------------

class InitialFlows : public ActivityRule {
public:
    InitialFlows() : ActivityRule("ACT-01", "15.7.18") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto* flow = element.tryAs<ActivityEdgeData>();
            if (!flow)
                continue;
            const Element* source = project.find(flow->source);
            const Element* target = project.find(flow->target);
            if (target && target->kind == K::InitialNode)
                out.push_back(report("incoming", {{"activity", placeOf(project, target->id)}}, {id, target->id}));
            if (element.kind != K::ObjectFlow || !source || source->kind != K::InitialNode)
                continue;
            Diagnostic d = report("object_flow", {{"activity", placeOf(project, source->id)}}, {id, source->id});
            if (canBeControl(project, id))
                d.fix = [wrong = id](Transaction& tx) {
                    if (canBeControl(tx.project(), wrong))
                        replaceKind(tx, wrong, K::ControlFlow);
                };
            out.push_back(std::move(d));
        }
    }

private:
    // At other nodes the kind of the neighbouring flows matters as well.
    static bool canBeControl(const Project& project, ElementId id) {
        const Element* element = project.find(id);
        if (!element || element->kind != K::ObjectFlow)
            return false;
        const auto& flow = element->as<ActivityEdgeData>();
        const Element* source = project.find(flow.source);
        const Element* target = project.find(flow.target);
        return source && source->kind == K::InitialNode && (isAction(target) || isFinal(target));
    }
};

// --- ACT-02 ------------------------------------------------------------------------------

class FinalFlows : public ActivityRule {
public:
    FinalFlows() : ActivityRule("ACT-02", "15.7.15") {}

    // No fix: the flow may be superfluous or drawn the wrong way round.
    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto* flow = element.tryAs<ActivityEdgeData>();
            const Element* source = flow ? project.find(flow->source) : nullptr;
            if (isFinal(source))
                out.push_back(report("message", {{"activity", placeOf(project, source->id)}}, {id, source->id}));
        }
    }
};

// --- ACT-03 and ACT-04 ---------------------------------------------------------------------

// The kind of node that the flows would fit, if it was mistaken for its
// counterpart; otherwise the kind it has.
K intendedKind(const Project& project, const Flows& flows, ElementId id) {
    const K kind = project.get(id).kind;
    const std::size_t in = flows.into(id).size();
    const std::size_t out = flows.from(id).size();
    const bool splits = in == 1 && out > 1;
    const bool unites = in > 1 && out == 1;
    switch (kind) {
    case K::DecisionNode: return unites && in > 2 ? K::MergeNode : kind;
    case K::MergeNode: return splits ? K::DecisionNode : kind;
    case K::ForkNode: return unites ? K::JoinNode : kind;
    case K::JoinNode: return splits ? K::ForkNode : kind;
    default: return kind;
    }
}

void offerCounterpart(const Project& project, const Flows& flows, ElementId id, Diagnostic& d) {
    if (intendedKind(project, flows, id) == project.get(id).kind)
        return;
    d.fix = [id](Transaction& tx) {
        const Element* element = tx.project().find(id);
        if (!element)
            return;
        const K kind = intendedKind(tx.project(), Flows(tx.project()), id);
        if (kind != element->kind)
            replaceKind(tx, id, kind);
    };
}

class DecisionFlows : public ActivityRule {
public:
    DecisionFlows() : ActivityRule("ACT-03", "15.7.12") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Flows flows(project);
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != K::DecisionNode)
                continue;
            const std::size_t in = flows.into(id).size();
            const std::size_t leaving = flows.from(id).size();
            if (in >= 1 && in <= 2 && leaving >= 1)
                continue;
            Diagnostic d = report("message",
                                  {{"activity", placeOf(project, id)},
                                   {"incoming", std::to_string(in)},
                                   {"outgoing", std::to_string(leaving)}},
                                  {id});
            offerCounterpart(project, flows, id, d);
            out.push_back(std::move(d));
        }
    }
};

class SingleFlow : public ActivityRule {
public:
    SingleFlow() : ActivityRule("ACT-04", "15.7.17, 15.7.20, 15.7.21") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Flows flows(project);
        for (const auto& [id, element] : project.elements()) {
            const bool fork = element.kind == K::ForkNode;
            if (!fork && element.kind != K::JoinNode && element.kind != K::MergeNode)
                continue;
            const std::size_t count = (fork ? flows.into(id) : flows.from(id)).size();
            if (count == 1)
                continue;
            Diagnostic d = report(fork ? "fork" : element.kind == K::JoinNode ? "join" : "merge",
                                  {{"activity", placeOf(project, id)}, {"count", std::to_string(count)}}, {id});
            offerCounterpart(project, flows, id, d);
            out.push_back(std::move(d));
        }
    }
};

// --- ACT-05 ------------------------------------------------------------------------------

class SameKind : public ActivityRule {
public:
    SameKind() : ActivityRule("ACT-05", "15.7.17, 15.7.21") {}

    // No fix: which of the flows is wrong is up to the user.
    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Flows flows(project);
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != K::ForkNode && element.kind != K::MergeNode)
                continue;
            Ids control, object;
            for (const Ids* side : {&flows.into(id), &flows.from(id)})
                for (const ElementId flow : *side)
                    (project.get(flow).kind == K::ObjectFlow ? object : control).push_back(flow);
            if (control.empty() || object.empty())
                continue;
            out.push_back(report(element.kind == K::ForkNode ? "fork" : "merge",
                                 {{"activity", placeOf(project, id)},
                                  {"control", std::to_string(control.size())},
                                  {"object", std::to_string(object.size())}},
                                 with(id, object.size() <= control.size() ? object : control)));
        }
    }
};

// --- ACT-06 ------------------------------------------------------------------------------

class SameActivity : public ActivityRule {
public:
    SameActivity() : ActivityRule("ACT-06", "15.7.2") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto* flow = element.tryAs<ActivityEdgeData>();
            if (!flow)
                continue;
            const Element* source = project.find(flow->source);
            const Element* target = project.find(flow->target);
            if ((flow->source && !source) || (flow->target && !target))
                continue; // REF-01
            if (!isActivityNode(source) || !isActivityNode(target)) {
                out.push_back(report("no_end", {{"activity", placeOf(project, id)}}, {id}));
                continue;
            }
            const ElementId home = activityOf(project, source->id);
            const Args ends{{"source", label(project, source->id)}, {"target", label(project, target->id)}};
            if (!home || home != activityOf(project, target->id)) {
                out.push_back(report("message", ends, {id, source->id, target->id}));
            } else if (home != activityOf(project, id)) {
                Diagnostic d = report("owner", ends, {id});
                d.fix = [misplaced = id](Transaction& tx) {
                    const ActivityEdgeData* current = flowOf(tx.project(), misplaced);
                    if (!current)
                        return;
                    const ElementId activity = activityOf(tx.project(), current->source);
                    if (activity && activity == activityOf(tx.project(), current->target) &&
                        activity != activityOf(tx.project(), misplaced))
                        tx.move(misplaced, activity);
                };
                out.push_back(std::move(d));
            }
        }
    }
};

// --- ACT-07 ------------------------------------------------------------------------------

// With a single way out there is nothing to decide, so only decisions with
// several are checked.
class DecisionGuards : public ActivityRule {
public:
    DecisionGuards() : ActivityRule("ACT-07", "", Severity::Warning) {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Flows flows(project);
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != K::DecisionNode || flows.from(id).size() < 2)
                continue;
            for (const ElementId flow : flows.from(id)) {
                if (!flowOf(project, flow)->guard.empty())
                    continue;
                Diagnostic d =
                    report("message",
                           {{"target", label(project, flowOf(project, flow)->target)}, {"activity", placeOf(project, id)}},
                           {flow, id});
                if (canBeElse(project, flows, flow))
                    d.fix = [flow](Transaction& tx) {
                        if (canBeElse(tx.project(), Flows(tx.project()), flow))
                            tx.edit(flow).as<ActivityEdgeData>().guard = "else";
                    };
                out.push_back(std::move(d));
            }
        }
    }

private:
    // "else" may stand at one flow only (15.3.3.6), so all others need a guard.
    static bool canBeElse(const Project& project, const Flows& flows, ElementId flow) {
        const ActivityEdgeData* data = flowOf(project, flow);
        const Element* decision = data ? project.find(data->source) : nullptr;
        if (!decision || decision->kind != K::DecisionNode || !data->guard.empty())
            return false;
        const Ids& leaving = flows.from(decision->id);
        return leaving.size() > 1 && std::all_of(leaving.begin(), leaving.end(), [&](ElementId id) {
                   const std::string& guard = flowOf(project, id)->guard;
                   return id == flow || (!guard.empty() && guard != "else");
               });
    }
};

} // namespace

void registerActivityRules(RuleRegistry& registry) {
    registry.add(std::make_unique<InitialFlows>());
    registry.add(std::make_unique<FinalFlows>());
    registry.add(std::make_unique<DecisionFlows>());
    registry.add(std::make_unique<SingleFlow>());
    registry.add(std::make_unique<SameKind>());
    registry.add(std::make_unique<SameActivity>());
    registry.add(std::make_unique<DecisionGuards>());
}

} // namespace kuml
