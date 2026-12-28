#include "validate/rule.h"

#include <doctest/doctest.h>

#include <functional>
#include <stdexcept>

using namespace kuml;

namespace {

class TestRule : public Rule {
public:
    using Check = std::function<void(std::vector<Diagnostic>&)>;
    TestRule(std::string id, Severity severity, Check check)
        : id_(std::move(id)), severity_(severity), check_(std::move(check)) {}
    std::string id() const override { return id_; }
    std::string titleKey() const override { return "test.title"; }
    std::string reference() const override { return {}; }
    Severity defaultSeverity() const override { return severity_; }
    void check(const Project&, std::vector<Diagnostic>& out) const override { check_(out); }

private:
    std::string id_;
    Severity severity_;
    Check check_;
};

void report(std::vector<Diagnostic>& out, std::string key) {
    Diagnostic d;
    d.messageKey = std::move(key);
    d.severity = Severity::Info; // validate() must replace it
    out.push_back(std::move(d));
}

void addRule(RuleRegistry& registry, std::string id, Severity severity, TestRule::Check check) {
    registry.add(std::make_unique<TestRule>(std::move(id), severity, std::move(check)));
}

std::vector<std::string> keys(const std::vector<Diagnostic>& diagnostics) {
    std::vector<std::string> result;
    for (const Diagnostic& d : diagnostics)
        result.push_back(d.messageKey);
    return result;
}

} // namespace

TEST_CASE("severities come from the settings, then from the rule") {
    const Project project = Project::create();
    RuleRegistry registry;
    int offRuns = 0;
    addRule(registry, "A", Severity::Warning, [](auto& out) { report(out, "a1"); report(out, "a2"); });
    addRule(registry, "B", Severity::Error, [](auto& out) { report(out, "b"); });
    addRule(registry, "C", Severity::Off, [&](auto& out) { ++offRuns; report(out, "c"); });
    addRule(registry, "D", Severity::Warning, [](auto& out) { report(out, "d"); });

    std::vector<Diagnostic> result = validate(project, registry, {});
    CHECK(keys(result) == std::vector<std::string>{"b", "a1", "a2", "d"}); // severe first, else rule order
    CHECK(result[0].severity == Severity::Error);
    CHECK(result[0].ruleId == "B");
    CHECK(result[1].severity == Severity::Warning);
    CHECK(offRuns == 0);

    result = validate(project, registry, {{"A", Severity::Error}, {"B", Severity::Off}, {"C", Severity::Info}, {"X", Severity::Error}});
    CHECK(keys(result) == std::vector<std::string>{"a1", "a2", "d", "c"});
    CHECK(result[0].severity == Severity::Error);
    CHECK(result[3].severity == Severity::Info);
    CHECK(offRuns == 1);
    CHECK(validate(project, RuleRegistry{}, {}).empty());
}

TEST_CASE("a rule that throws does not stop the others") {
    const Project project = Project::create();
    RuleRegistry registry;
    addRule(registry, "BAD", Severity::Error, [](auto& out) { report(out, "partial"); throw std::runtime_error("oops"); });
    addRule(registry, "WORSE", Severity::Error, [](auto&) { throw 42; });
    addRule(registry, "GOOD", Severity::Error, [](auto& out) { report(out, "good"); });
    const std::vector<Diagnostic> result = validate(project, registry, {});
    CHECK(keys(result) == std::vector<std::string>{"partial", "good", "rule_common.rule_failed", "rule_common.rule_failed"});
    CHECK(result[2].ruleId == "BAD");
    CHECK(result[2].args == std::vector<std::pair<std::string, std::string>>{{"rule", "BAD"}, {"reason", "oops"}});
    CHECK(result[3].ruleId == "WORSE");
}
