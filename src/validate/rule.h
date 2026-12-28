#pragma once

#include "core/command/transaction.h"
#include "core/project.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

enum class Severity : std::uint8_t { Off, Info, Warning, Error };

struct Diagnostic {
    std::string ruleId; // "CLS-01"
    Severity severity = Severity::Error; // set by validate()
    // i18n key plus arguments, never a finished sentence.
    std::string messageKey;
    std::vector<std::pair<std::string, std::string>> args;
    std::vector<ElementId> elements;       // the first one is the main culprit
    std::function<void(Transaction&)> fix; // empty: no quick fix
    // Only for problems of one diagram, such as a view without its element.
    DiagramId diagram;
    std::vector<ViewId> views;
};

// One rule from the table in PLAN.md chapter 5. Stateless.
class Rule {
public:
    virtual ~Rule() = default;
    virtual std::string id() const = 0;       // "CLS-01"
    virtual std::string titleKey() const = 0; // "rule_class.CLS-01.title"
    virtual std::string reference() const = 0; // "9.9.4", or empty for our own rules
    virtual Severity defaultSeverity() const = 0;
    virtual void check(const Project& project, std::vector<Diagnostic>& out) const = 0;
};

class RuleRegistry {
public:
    void add(std::unique_ptr<Rule> rule) { rules_.push_back(std::move(rule)); }
    const std::vector<std::unique_ptr<Rule>>& rules() const { return rules_; }

    static RuleRegistry createDefault(); // all rules of the application

private:
    std::vector<std::unique_ptr<Rule>> rules_;
};

// Severities changed by the user; missing rules use their default.
using RuleSettings = std::map<std::string, Severity>;

// Runs every rule that is not Off. Implemented by task E.
std::vector<Diagnostic> validate(const Project& project, const RuleRegistry& registry,
                                 const RuleSettings& settings);

// One function per folder in rules/, each owned by one task.
void registerCommonRules(RuleRegistry& registry);   // REF-*, task E
void registerClassRules(RuleRegistry& registry);    // CLS-*, task G
void registerUseCaseRules(RuleRegistry& registry);  // UC-*,  task H
void registerStateRules(RuleRegistry& registry);    // SM-*,  task I
void registerActivityRules(RuleRegistry& registry); // ACT-*, task J
void registerSequenceRules(RuleRegistry& registry); // SEQ-*, task K

} // namespace kuml
