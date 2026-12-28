#include "core/command/model_edits.h"
#include "core/query/hierarchy.h"
#include "validate/rules/class/class_edits.h"
#include "validate/rules/class/class_rules.h"

#include <algorithm>
#include <map>
#include <set>

namespace kuml {

namespace {

const Element* findKind(const Project& project, ElementId id, ElementKind kind) {
    const Element* element = project.find(id);
    return element && element->kind == kind ? element : nullptr;
}

// Several names, cut off where a list would no longer be readable.
std::string nameList(const Project& project, const std::vector<ElementId>& elements) {
    constexpr std::size_t kMost = 6;
    std::string text;
    for (std::size_t i = 0; i < std::min(elements.size(), kMost); ++i)
        text += (i == 0 ? "" : ", ") + labelOf(project, elements[i]);
    return elements.size() > kMost ? text + ", …" : text;
}

// UML allows several general classes; this application does not. Interfaces and
// data types are free to have more than one.
class SingleSuperclass : public ClassRule {
public:
    SingleSuperclass() : ClassRule("CLS-01", "") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Hierarchy hierarchy(project);
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != ElementKind::Class)
                continue;
            std::vector<ElementId> involved{id};
            std::vector<ElementId> superclasses;
            for (const ElementId general : hierarchy.directGenerals(id))
                if (findKind(project, general, ElementKind::Class))
                    superclasses.push_back(general);
            if (superclasses.size() < 2)
                continue;
            involved.insert(involved.end(), superclasses.begin(), superclasses.end());
            // No fix: only the user knows which superclass is the right one.
            out.push_back(report("message",
                                 {{"class", labelOf(project, id)}, {"superclasses", nameList(project, superclasses)}},
                                 std::move(involved)));
        }
    }
};

// The groups of classifiers that are generals of each other: the strongly
// connected components (Tarjan), without recursion as a chain can be long.
std::vector<std::vector<ElementId>> generalizationCycles(const Project& project, const Hierarchy& hierarchy) {
    struct State {
        std::size_t index = 0;
        std::size_t low = 0;
        bool onStack = false;
    };
    struct Visit {
        ElementId id;
        std::size_t next = 0; // the general to look at
    };
    std::map<ElementId, State> states;
    std::vector<ElementId> stack;
    std::vector<Visit> open;
    std::vector<std::vector<ElementId>> cycles;
    const auto enter = [&](ElementId id) {
        const std::size_t index = states.size();
        states[id] = {index, index, true};
        stack.push_back(id);
        open.push_back({id});
    };
    for (const auto& [start, element] : project.elements()) {
        if (hierarchy.directGenerals(start).empty() || states.contains(start))
            continue;
        enter(start);
        while (!open.empty()) {
            const ElementId id = open.back().id;
            State& state = states.at(id);
            const std::vector<ElementId>& generals = hierarchy.directGenerals(id);
            if (open.back().next < generals.size()) {
                const ElementId general = generals[open.back().next++];
                const auto known = states.find(general);
                if (known == states.end())
                    enter(general);
                else if (known->second.onStack)
                    state.low = std::min(state.low, known->second.index);
                continue;
            }
            open.pop_back();
            if (!open.empty()) {
                State& below = states.at(open.back().id);
                below.low = std::min(below.low, state.low);
            }
            if (state.low != state.index)
                continue;
            std::vector<ElementId> group;
            do {
                group.push_back(stack.back());
                states.at(stack.back()).onStack = false;
                stack.pop_back();
            } while (group.back() != id);
            if (group.size() > 1 || std::ranges::find(generals, id) != generals.end())
                cycles.push_back(std::move(group));
        }
    }
    return cycles;
}

class NoInheritanceCycles : public ClassRule {
public:
    NoInheritanceCycles() : ClassRule("CLS-02", "9.9.4") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (std::vector<ElementId>& cycle : generalizationCycles(project, Hierarchy(project))) {
            if (cycle.size() > 1) {
                // No fix: any of the lines could be the wrong one.
                std::string names = nameList(project, cycle);
                out.push_back(report("message", {{"classes", std::move(names)}}, std::move(cycle)));
                continue;
            }
            Diagnostic d = report("self", {{"class", labelOf(project, cycle.front())}}, cycle);
            d.fix = [id = cycle.front()](Transaction& tx) { removeSelfGeneralizations(tx, id); };
            out.push_back(std::move(d));
        }
    }

private:
    static void removeSelfGeneralizations(Transaction& tx, ElementId classifier) {
        std::set<ElementId> lines;
        for (const auto& [id, element] : tx.project().elements())
            if (element.kind == ElementKind::Generalization &&
                element.as<RelationshipData>() == RelationshipData{classifier, classifier})
                lines.insert(id);
        eraseElements(tx, lines);
    }
};

class NoFinalParents : public ClassRule {
public:
    NoFinalParents() : ClassRule("CLS-03", "9.9.4") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != ElementKind::Generalization)
                continue;
            const auto& link = element.as<RelationshipData>();
            const Element* general = project.find(link.target);
            const auto* data = general ? general->tryAs<ClassifierData>() : nullptr;
            if (!data || !data->isLeaf || !project.find(link.source))
                continue;
            // No fix: either the line or the "final" mark of the parent is wrong.
            out.push_back(report("message",
                                 {{"class", labelOf(project, link.source)}, {"parent", labelOf(project, link.target)}},
                                 {link.source, link.target, id}));
        }
    }
};

class RealizeInterfaces : public ClassRule {
public:
    RealizeInterfaces() : ClassRule("CLS-09", "") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != ElementKind::Generalization)
                continue;
            const auto& link = element.as<RelationshipData>();
            const bool classInherits = findKind(project, link.source, ElementKind::Class) &&
                                       findKind(project, link.target, ElementKind::Interface);
            const bool interfaceInherits = findKind(project, link.source, ElementKind::Interface) &&
                                           findKind(project, link.target, ElementKind::Class);
            if (!classInherits && !interfaceInherits)
                continue;
            Diagnostic d = report(classInherits ? "message" : "reversed",
                                  {{"class", labelOf(project, classInherits ? link.source : link.target)},
                                   {"interface", labelOf(project, classInherits ? link.target : link.source)}},
                                  {id, link.source, link.target});
            // The other direction has no counterpart, so it needs the user.
            if (classInherits)
                d.fix = [line = id](Transaction& tx) { convertToRealization(tx, line); };
            out.push_back(std::move(d));
        }
    }
};

} // namespace

void registerGeneralizationRules(RuleRegistry& registry) {
    registry.add(std::make_unique<SingleSuperclass>());
    registry.add(std::make_unique<NoInheritanceCycles>());
    registry.add(std::make_unique<NoFinalParents>());
    registry.add(std::make_unique<RealizeInterfaces>());
}

} // namespace kuml
