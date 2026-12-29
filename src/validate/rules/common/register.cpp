#include "core/command/model_edits.h"
#include "validate/rule.h"
#include "validate/rules/common/references.h"

#include <set>
#include <string>
#include <utility>

namespace kuml {

namespace {

// Unnamed elements, such as most lines, are shown by their id.
std::string label(const std::string& name, std::uint64_t id) {
    return name.empty() ? "#" + std::to_string(id) : name;
}

// The fixes run later, possibly after other fixes or changes, so each one looks
// at the project again and does nothing if the problem is gone.

void clearReference(Transaction& tx, ElementId from, const std::string& field, ElementId missing) {
    const Element* element = tx.project().find(from);
    if (!element || tx.project().find(missing))
        return;
    // A line that lost an end cannot stay: without it, it would only be a
    // problem of another rule. It goes, as when the end itself is deleted.
    ElementId line;
    if (field == "source" || field == "target" || field == "memberEnd") {
        line = from;
    } else if (const auto* property = element->tryAs<PropertyData>(); property && field == "type" &&
                                                                       property->type == missing &&
                                                                       tx.project().find(property->association)) {
        line = property->association;
    }
    if (line) {
        eraseElements(tx, {line});
        return;
    }
    forEachReference(tx.edit(from).data, [&](const char* name, auto& reference) {
        if (field != name)
            return;
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(reference)>, ElementId>) {
            if (reference == missing)
                reference = {};
        } else {
            std::erase(reference, missing);
        }
    });
}

void removeView(Transaction& tx, DiagramId diagramId, ViewId view, ElementId missing) {
    const Diagram* current = tx.project().find(diagramId);
    if (!current || tx.project().find(missing))
        return;
    const auto node = current->nodes.find(view);
    const auto edge = current->edges.find(view);
    if (node != current->nodes.end() && node->second.element == missing) {
        const ViewId parent = node->second.parent;
        Diagram& diagram = tx.edit(diagramId);
        diagram.nodes.erase(view);
        // Nothing may point to the removed node.
        for (auto& [id, other] : diagram.nodes)
            if (other.parent == view)
                other.parent = parent == id ? ViewId{} : parent;
        std::erase_if(diagram.edges, [&](const auto& entry) {
            return entry.second.source == view || entry.second.target == view;
        });
    } else if (edge != current->edges.end() && edge->second.element == missing) {
        tx.edit(diagramId).edges.erase(view);
    }
}

// Nothing refers to an element that no longer exists.
class DanglingReferences : public Rule {
public:
    std::string id() const override { return "REF-01"; }
    std::string titleKey() const override { return "rule_common.REF-01.title"; }
    std::string reference() const override { return {}; }
    Severity defaultSeverity() const override { return Severity::Error; }

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const auto missing = [&](ElementId id) { return id && !project.find(id); };

        for (const auto& [id, element] : project.elements()) {
            std::set<std::pair<std::string, ElementId>> reported; // the fix clears all equal ones
            forEachReference(element.data, [&, from = id](const char* field, const auto& reference) {
                const auto test = [&](ElementId target) {
                    if (!missing(target) || !reported.emplace(field, target).second)
                        return;
                    Diagnostic d = report(std::string("reference.") + field, {{"element", label(element.name, from.value)}});
                    d.elements = {from};
                    d.fix = [from, name = std::string(field), target](Transaction& tx) {
                        clearReference(tx, from, name, target);
                    };
                    out.push_back(std::move(d));
                };
                if constexpr (std::is_same_v<std::remove_cvref_t<decltype(reference)>, ElementId>)
                    test(reference);
                else
                    for (const ElementId target : reference)
                        test(target);
            });
        }

        for (const auto& [id, diagram] : project.diagrams()) {
            const std::string name = label(diagram.name, id.value);
            if (missing(diagram.context)) {
                // No fix: which element the diagram should show is up to the user.
                Diagnostic d = report("diagram_context", {{"diagram", name}});
                d.elements = {diagram.context};
                out.push_back(std::move(d));
            }
            const auto testView = [&, diagramId = id](ViewId view, ElementId target, const char* key) {
                if (!missing(target))
                    return;
                Diagnostic d = report(key, {{"diagram", name}});
                d.elements = {target};
                d.fix = [diagramId, view, target](Transaction& tx) { removeView(tx, diagramId, view, target); };
                out.push_back(std::move(d));
            };
            for (const auto& [view, node] : diagram.nodes)
                testView(view, node.element, "node_view");
            for (const auto& [view, edge] : diagram.edges)
                testView(view, edge.element, "edge_view");
        }
    }

private:
    Diagnostic report(const std::string& key, std::vector<std::pair<std::string, std::string>> args) const {
        Diagnostic d;
        d.ruleId = id();
        d.messageKey = "rule_common.REF-01." + key;
        d.args = std::move(args);
        return d;
    }
};

} // namespace

void registerCommonRules(RuleRegistry& registry) { registry.add(std::make_unique<DanglingReferences>()); }

} // namespace kuml
