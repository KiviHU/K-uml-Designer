#include "validate/rule.h"

#include <algorithm>
#include <exception>
#include <iterator>

namespace kuml {

namespace {

// A broken rule is reported like any other problem: silently showing fewer
// problems would look as if the model were fine.
Diagnostic ruleFailed(const std::string& ruleId, const char* reason) {
    Diagnostic d;
    d.ruleId = ruleId;
    d.severity = Severity::Warning;
    d.messageKey = "rule_common.rule_failed";
    d.args = {{"rule", ruleId}, {"reason", reason}};
    return d;
}

} // namespace

std::vector<Diagnostic> validate(const Project& project, const RuleRegistry& registry,
                                 const RuleSettings& settings) {
    std::vector<Diagnostic> result;
    for (const auto& rule : registry.rules()) {
        std::string id;
        std::vector<Diagnostic> found;
        std::vector<Diagnostic> failure;
        Severity severity = Severity::Off;
        try {
            id = rule->id();
            const auto setting = settings.find(id);
            severity = setting == settings.end() ? rule->defaultSeverity() : setting->second;
            if (severity == Severity::Off)
                continue;
            rule->check(project, found);
        } catch (const std::exception& e) {
            failure.push_back(ruleFailed(id, e.what()));
        } catch (...) {
            failure.push_back(ruleFailed(id, "?"));
        }
        for (Diagnostic& d : found) {
            d.severity = severity;
            if (d.ruleId.empty())
                d.ruleId = id;
        }
        // What the rule found before it failed is still valid.
        std::move(found.begin(), found.end(), std::back_inserter(result));
        std::move(failure.begin(), failure.end(), std::back_inserter(result));
    }
    // The most severe first; otherwise in the order of the rules and their findings.
    std::stable_sort(result.begin(), result.end(),
                     [](const Diagnostic& a, const Diagnostic& b) { return a.severity > b.severity; });
    return result;
}

} // namespace kuml
