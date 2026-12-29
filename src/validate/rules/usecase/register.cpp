// The rules for use cases: PLAN.md chapter 5, UML 2.5.1 clause 18.
//
// The model may be damaged in any way. References to elements that do not exist
// are left to REF-01, so that one mistake is one problem.

#include "core/command/model_edits.h"
#include "validate/rules/class/class_rules.h" // labelOf, memberEnds

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

namespace {

using K = ElementKind;
using Ids = std::vector<ElementId>;

const Element* findKind(const Project& project, ElementId id, K kind) {
    const Element* element = project.find(id);
    return element && element->kind == kind ? element : nullptr;
}

bool has(const Ids& ids, ElementId id) { return std::ranges::find(ids, id) != ids.end(); }

// The fixed facts of a rule. Subclasses only check.
class UseCaseRule : public Rule {
public:
    UseCaseRule(const char* id, const char* reference) : id_(id), reference_(reference) {}
    std::string id() const override { return id_; }
    std::string titleKey() const override { return key("title"); }
    std::string reference() const override { return reference_; }
    Severity defaultSeverity() const override { return Severity::Error; }

protected:
    std::string key(const char* name) const { return "rule_usecase." + std::string(id_) + "." + name; }
    Diagnostic report(const char* message, std::vector<std::pair<std::string, std::string>> args,
                      Ids elements) const {
        Diagnostic d;
        d.ruleId = id_;
        d.messageKey = key(message);
        d.args = std::move(args);
        d.elements = std::move(elements);
        return d;
    }

private:
    const char* id_;
    const char* reference_;
};

// --- UC-01 -------------------------------------------------------------------

class Named : public UseCaseRule {
public:
    Named() : UseCaseRule("UC-01", "18.2.1, 18.2.5") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            if ((element.kind != K::Actor && element.kind != K::UseCase) ||
                element.name.find_first_not_of(" \t\r\n") != std::string::npos)
                continue;
            // No fix: only the user knows the name.
            out.push_back(report(element.kind == K::Actor ? "actor" : "usecase",
                                 {{"id", "#" + std::to_string(id.value)}}, {id}));
        }
    }
};

// --- UC-02 -------------------------------------------------------------------

using Links = std::map<ElementId, Ids>;

// Everything that can be reached, in the order in which the search leaves it.
// Without recursion, as a chain can be long.
void visit(const Links& links, ElementId start, std::set<ElementId>& seen, Ids& finished) {
    struct Step {
        ElementId id;
        std::size_t next = 0;
    };
    if (!seen.insert(start).second)
        return;
    std::vector<Step> open{{start}};
    while (!open.empty()) {
        const ElementId id = open.back().id;
        const auto found = links.find(id);
        if (found != links.end() && open.back().next < found->second.size()) {
            const ElementId target = found->second[open.back().next++];
            if (seen.insert(target).second)
                open.push_back({target});
            continue;
        }
        finished.push_back(id);
        open.pop_back();
    }
}

class NoIncludeCycles : public UseCaseRule {
public:
    NoIncludeCycles() : UseCaseRule("UC-02", "18.2.5") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        Links forward, backward;
        for (const auto& [id, element] : project.elements()) {
            if (element.kind != K::Include)
                continue;
            const auto& link = element.as<RelationshipData>();
            if (!findKind(project, link.source, K::UseCase) || !findKind(project, link.target, K::UseCase))
                continue;
            forward[link.source].push_back(link.target);
            backward[link.target].push_back(link.source);
        }
        // The groups that include each other: strongly connected components (Kosaraju).
        std::set<ElementId> seen;
        Ids order;
        for (const auto& [id, targets] : forward)
            visit(forward, id, seen, order);
        seen.clear();
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            Ids group;
            visit(backward, *it, seen, group);
            if (group.size() > 1) {
                std::ranges::sort(group);
                // No fix: any of the lines could be the wrong one.
                std::string names = nameList(project, group);
                out.push_back(report("message", {{"usecases", std::move(names)}}, std::move(group)));
            } else if (const auto own = forward.find(*it);
                       group.size() == 1 && own != forward.end() && has(own->second, *it)) {
                Diagnostic d = report("self", {{"usecase", labelOf(project, *it)}}, {*it});
                d.fix = [id = *it](Transaction& tx) { removeSelfIncludes(tx, id); };
                out.push_back(std::move(d));
            }
        }
    }

private:
    // Cut off where a list would no longer be readable.
    static std::string nameList(const Project& project, const Ids& ids) {
        constexpr std::size_t kMost = 6;
        std::string text;
        for (std::size_t i = 0; i < std::min(ids.size(), kMost); ++i)
            text += (i == 0 ? "" : ", ") + labelOf(project, ids[i]);
        return ids.size() > kMost ? text + ", …" : text;
    }
    static void removeSelfIncludes(Transaction& tx, ElementId useCase) {
        std::set<ElementId> lines;
        for (const auto& [id, element] : tx.project().elements())
            if (element.kind == K::Include && element.as<RelationshipData>() == RelationshipData{useCase, useCase})
                lines.insert(id);
        eraseElements(tx, lines);
    }
};

// --- UC-03 -------------------------------------------------------------------

class NoAssociatedUseCases : public UseCaseRule {
public:
    NoAssociatedUseCases() : UseCaseRule("UC-03", "18.2.5") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto ends = memberEnds(project, element);
            if (!ends)
                continue;
            const Element* first = findKind(project, (*ends)[0]->as<PropertyData>().type, K::UseCase);
            const Element* second = findKind(project, (*ends)[1]->as<PropertyData>().type, K::UseCase);
            if (!first || !second || first == second)
                continue;
            const Ids& others = second->as<UseCaseData>().subjects;
            for (const ElementId subject : first->as<UseCaseData>().subjects) {
                if (!project.find(subject) || !has(others, subject))
                    continue;
                // No fix: it could be meant as include, extend or generalization.
                out.push_back(report("message",
                                     {{"first", labelOf(project, first->id)},
                                      {"second", labelOf(project, second->id)},
                                      {"subject", labelOf(project, subject)}},
                                     {id, first->id, second->id, subject}));
                break; // one problem, however many subjects they share
            }
        }
    }
};

// --- UC-04 -------------------------------------------------------------------

class OwnExtensionPoints : public UseCaseRule {
public:
    OwnExtensionPoints() : UseCaseRule("UC-04", "18.2.2") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto* extend = element.tryAs<ExtendData>();
            if (!extend || !project.find(extend->source) || !findKind(project, extend->target, K::UseCase))
                continue;
            std::vector<std::pair<std::string, std::string>> args{{"extension", labelOf(project, extend->source)},
                                                                  {"extended", labelOf(project, extend->target)}};
            Diagnostic d;
            if (extend->extensionPoints.empty()) { // extensionLocation [1..*]
                d = report("none", std::move(args), {id, extend->target, extend->source});
            } else {
                const auto foreign = std::ranges::find_if(extend->extensionPoints, [&](ElementId point) {
                    return isForeign(project, point, extend->target);
                });
                if (foreign == extend->extensionPoints.end())
                    continue;
                args.emplace_back("point", labelOf(project, *foreign));
                d = report("message", std::move(args), {id, extend->target, *foreign});
            }
            // Without a choice the right extension point is known.
            if (!repaired(project, *extend).empty())
                d.fix = [line = id](Transaction& tx) { repair(tx, line); };
            out.push_back(std::move(d));
        }
    }

private:
    static bool isForeign(const Project& project, ElementId id, ElementId useCase) {
        const Element* point = project.find(id);
        return point && (point->kind != K::ExtensionPoint || point->owner != useCase);
    }
    // The extension points without the foreign ones. If that leaves none, the only
    // one of the extended use case; empty if there is a choice or nothing to choose.
    static Ids repaired(const Project& project, const ExtendData& extend) {
        Ids points = extend.extensionPoints;
        std::erase_if(points, [&](ElementId point) { return isForeign(project, point, extend.target); });
        if (!points.empty())
            return points;
        for (const ElementId child : project.get(extend.target).children)
            if (findKind(project, child, K::ExtensionPoint))
                points.push_back(child);
        return points.size() == 1 ? points : Ids{};
    }
    static void repair(Transaction& tx, ElementId id) {
        const Element* element = findKind(tx.project(), id, K::Extend);
        if (!element || !findKind(tx.project(), element->as<ExtendData>().target, K::UseCase))
            return;
        Ids points = repaired(tx.project(), element->as<ExtendData>());
        if (!points.empty() && points != element->as<ExtendData>().extensionPoints)
            tx.edit(id).as<ExtendData>().extensionPoints = std::move(points);
    }
};

} // namespace

void registerUseCaseRules(RuleRegistry& registry) {
    registry.add(std::make_unique<Named>());
    registry.add(std::make_unique<NoIncludeCycles>());
    registry.add(std::make_unique<NoAssociatedUseCases>());
    registry.add(std::make_unique<OwnExtensionPoints>());
}

} // namespace kuml
