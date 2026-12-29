#pragma once

// What every quick fix has to do, checked against all rules of the application.

#include "../core/builder.h"
#include "validate/rule.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <string>

namespace kuml::test {

// Applies the fix of `problem` as one undo step: the problem goes, no rule gets
// more errors than before, running it again changes nothing and undo brings the
// identical project back.
inline void checkFix(Builder& b, const Diagnostic& problem) {
    REQUIRE(problem.fix);
    const RuleRegistry rules = RuleRegistry::createDefault();
    const auto errors = [&] {
        std::map<std::string, std::size_t> result;
        for (const Diagnostic& d : validate(b.project, rules, {}))
            if (d.severity == Severity::Error)
                ++result[d.ruleId];
        return result;
    };
    const auto same = [&] {
        const std::vector<Diagnostic> found = validate(b.project, rules, {});
        return std::ranges::count_if(found, [&](const Diagnostic& d) { return d.messageKey == problem.messageKey; });
    };
    const Project before = b.project;
    std::map<std::string, std::size_t> errorsBefore = errors();
    const auto problemsBefore = same();
    {
        Transaction tx(b.project);
        problem.fix(tx);
        REQUIRE(tx.commit(b.stack, "test"));
    }
    CHECK(same() < problemsBefore);
    for (const auto& [rule, count] : errors()) {
        CAPTURE(rule);
        CHECK(count <= errorsBefore[rule]);
    }
    {
        Transaction tx(b.project);
        problem.fix(tx);
        CHECK_FALSE(tx.commit(b.stack, "test"));
    }
    const Project after = b.project;
    b.stack.undo(b.project);
    CHECK((b.project == before));
    b.stack.redo(b.project);
    CHECK((b.project == after));
}

} // namespace kuml::test
