#pragma once

// Shared by the CLS rules. All of them must survive damaged models: a reference
// may be empty, point to nothing, or point to an element of the wrong kind.

#include "validate/rule.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

// The fixed facts of a rule. Subclasses only check.
class ClassRule : public Rule {
public:
    ClassRule(const char* id, const char* reference) : id_(id), reference_(reference) {}
    std::string id() const override { return id_; }
    std::string titleKey() const override { return key("title"); }
    std::string reference() const override { return reference_; }
    Severity defaultSeverity() const override { return Severity::Error; }

protected:
    std::string key(const std::string& name) const { return "rule_class." + std::string(id_) + "." + name; }
    Diagnostic report(const std::string& message, std::vector<std::pair<std::string, std::string>> args,
                      std::vector<ElementId> elements) const {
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

// The name; for unnamed elements the classes at both ends of an association, the
// name of the owner, or as a last resort the id.
std::string labelOf(const Project& project, ElementId element);

// Both ends of an association, or nothing if one of them is not a property.
std::optional<std::array<const Element*, 2>> memberEnds(const Project& project, const Element& association);

void registerGeneralizationRules(RuleRegistry& registry); // CLS-01, 02, 03, 09
void registerAssociationRules(RuleRegistry& registry);    // CLS-04, 05, 06
void registerMemberRules(RuleRegistry& registry);         // CLS-07, 08

} // namespace kuml
