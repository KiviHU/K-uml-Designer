#include "../../core/builder.h"
#include "core/sample.h"
#include "validate/rule.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <random>

using namespace kuml;
using K = ElementKind;
using P = PseudostateKind;

namespace {

struct Model : test::Builder {
    RuleRegistry registry;
    ElementId machine, region;

    Model() {
        registerStateRules(registry);
        machine = add(K::StateMachine, root(), "Gép");
        region = add(K::Region, machine);
    }
    ElementId state(const char* name) { return add(K::State, region, name); }
    ElementId pseudostate(P kind) { return pseudostate(kind, region); }
    ElementId pseudostate(P kind, ElementId owner) { return add(K::Pseudostate, owner, "", PseudostateData{kind}); }
    ElementId connect(ElementId source, ElementId target, const char* guard = "") {
        return add(K::Transition, region, "", TransitionData{source, target, {}, guard});
    }
    // Only the findings of one rule.
    std::vector<Diagnostic> check(const std::string& rule) const {
        std::vector<Diagnostic> found = validate(project, registry, {});
        std::erase_if(found, [&](const Diagnostic& d) { return d.ruleId != rule; });
        return found;
    }
    // Applies the fix twice; the second time must not matter.
    void fix(const Diagnostic& d) {
        REQUIRE(d.fix);
        change([&](Transaction& tx) {
            d.fix(tx);
            d.fix(tx);
            return true;
        });
    }
};

bool is(const Diagnostic& d, const char* key, std::vector<ElementId> elements) {
    return d.messageKey == std::string("rule_state.") + key && d.elements == elements;
}

} // namespace

TEST_CASE("the state machine rules are part of the application and have texts") {
    const RuleRegistry all = RuleRegistry::createDefault();
    Model m;
    REQUIRE(m.registry.rules().size() == 9);
    int number = 0;
    for (const auto& rule : m.registry.rules()) {
        const std::string id = "SM-0" + std::to_string(++number);
        CHECK(rule->id() == id);
        CHECK(rule->titleKey() == "rule_state." + id + ".title");
        CHECK(rule->defaultSeverity() == (number == 9 ? Severity::Warning : Severity::Error));
        CHECK(rule->reference().empty() == (number == 9));
        CHECK(std::any_of(all.rules().begin(), all.rules().end(), [&](const auto& r) { return r->id() == id; }));
    }
    for (const char* language : {"en", "de", "hu"}) {
        std::ifstream in(std::string(KUML_ASSETS_DIR) + "/lang/" + language + "/rule_state.json", std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        for (const char* key :
             {"SM-01.title", "SM-01.message", "SM-02.title", "SM-02.too_many", "SM-02.condition", "SM-03.title",
              "SM-03.message", "SM-04.title", "SM-04.fork", "SM-04.join", "SM-05.title", "SM-05.fork", "SM-05.join",
              "SM-06.title", "SM-06.choice", "SM-06.junction", "SM-07.title", "SM-07.message", "SM-07.owner",
              "SM-07.no_end", "SM-08.title", "SM-08.message", "SM-09.title", "SM-09.message", "SM-09.final"}) {
            CAPTURE(key);
            CHECK(text.find('"' + std::string(key) + "\":") != std::string::npos);
        }
    }
    CHECK(validate(makeSampleProject(), m.registry, {}).empty());
}

TEST_CASE("SM-01: one initial pseudostate per region") {
    Model m;
    const ElementId first = m.pseudostate(P::Initial);
    const ElementId a = m.state("A");
    const ElementId inner = m.add(K::Region, a);
    m.pseudostate(P::Initial, inner);
    CHECK(m.check("SM-01").empty()); // one in each region

    const ElementId second = m.pseudostate(P::Initial);
    m.connect(second, a);
    auto found = m.check("SM-01");
    REQUIRE(found.size() == 1);
    CHECK(is(found[0], "SM-01.message", {second, first}));
    CHECK(found[0].args == std::vector<std::pair<std::string, std::string>>{{"state", "Gép"}, {"count", "2"}});
    SUBCASE("the one without a transition can go") {
        m.fix(found[0]);
        CHECK_FALSE(m.project.find(first));
        CHECK(m.project.find(second));
        CHECK(m.check("SM-01").empty());
    }
    SUBCASE("but not if both are in use") {
        m.connect(first, a);
        CHECK_FALSE(m.check("SM-01")[0].fix);
    }
}

TEST_CASE("SM-02: the transition from the initial pseudostate") {
    Model m;
    const ElementId initial = m.pseudostate(P::Initial);
    const ElementId a = m.state("A");
    const ElementId t = m.connect(initial, a);
    m.connect(a, a, "x > 0");
    CHECK(m.check("SM-02").empty());
    SUBCASE("only one") {
        const ElementId other = m.connect(initial, a);
        const auto found = m.check("SM-02");
        REQUIRE(found.size() == 1);
        CHECK(is(found[0], "SM-02.too_many", {initial, t, other}));
        CHECK_FALSE(found[0].fix);
    }
    SUBCASE("without trigger and guard") {
        m.change([&](Transaction& tx) {
            tx.edit(t).as<TransitionData>() = {initial, a, {{TriggerKind::Any, {}, ""}}, "ok", "go()"};
            return true;
        });
        const auto found = m.check("SM-02");
        REQUIRE(found.size() == 1);
        CHECK(is(found[0], "SM-02.condition", {t, initial}));
        m.fix(found[0]);
        CHECK(m.check("SM-02").empty());
        CHECK(m.project.get(t).as<TransitionData>().effect == "go()"); // an effect is allowed
    }
}

TEST_CASE("SM-03: no transition leaves a final state") {
    Model m;
    const ElementId a = m.state("A");
    const ElementId final = m.add(K::FinalState, m.region);
    m.connect(a, final);
    CHECK(m.check("SM-03").empty());
    const ElementId t = m.connect(final, a);
    const auto found = m.check("SM-03");
    REQUIRE(found.size() == 1);
    CHECK(is(found[0], "SM-03.message", {t, final}));
}

TEST_CASE("SM-04: number of transitions at fork and join") {
    Model m;
    const ElementId a = m.state("A"), b = m.state("B"), c = m.state("C");
    const ElementId fork = m.pseudostate(P::Fork), join = m.pseudostate(P::Join);
    m.connect(a, fork);
    m.connect(fork, b);
    m.connect(b, join);
    m.connect(join, a);
    auto found = m.check("SM-04");
    REQUIRE(found.size() == 2);
    CHECK(is(found[0], "SM-04.fork", {fork}));
    CHECK(found[0].args[1].second == "1");
    CHECK(found[0].args[2].second == "1");
    CHECK(is(found[1], "SM-04.join", {join}));
    m.connect(fork, c);
    m.connect(c, join);
    CHECK(m.check("SM-04").empty());
    m.connect(c, fork);
    m.connect(join, c);
    CHECK(m.check("SM-04").size() == 2); // two incoming, two outgoing
}

TEST_CASE("SM-05: no trigger or guard at fork and join") {
    Model m;
    const ElementId a = m.state("A"), b = m.state("B");
    const ElementId fork = m.pseudostate(P::Fork), join = m.pseudostate(P::Join);
    m.connect(a, fork, "x"); // allowed on this side
    m.connect(join, b, "x");
    m.connect(fork, b);
    CHECK(m.check("SM-05").empty());
    const ElementId out = m.connect(fork, a, "x");
    const ElementId in = m.connect(b, join, "x");
    const auto found = m.check("SM-05");
    REQUIRE(found.size() == 2);
    CHECK(is(found[0], "SM-05.fork", {out, fork}));
    CHECK(is(found[1], "SM-05.join", {in, join}));
    for (const Diagnostic& d : found)
        m.fix(d);
    CHECK(m.check("SM-05").empty());
}

TEST_CASE("SM-06: choice and junction need both sides") {
    Model m;
    const ElementId a = m.state("A");
    const ElementId choice = m.pseudostate(P::Choice), junction = m.pseudostate(P::Junction);
    m.connect(a, choice);
    m.connect(junction, a);
    const auto found = m.check("SM-06");
    REQUIRE(found.size() == 2);
    CHECK(is(found[0], "SM-06.choice", {choice}));
    CHECK(is(found[1], "SM-06.junction", {junction}));
    m.connect(choice, junction);
    CHECK(m.check("SM-06").empty());
}

TEST_CASE("SM-07: transitions stay within one state machine") {
    Model m;
    const ElementId a = m.state("A"), b = m.state("B");
    const ElementId t = m.connect(a, b);
    CHECK(m.check("SM-07").empty());
    const ElementId other = m.add(K::Region, m.add(K::StateMachine, m.root(), "Másik"));
    SUBCASE("ends in two machines") {
        const ElementId c = m.add(K::State, other, "C");
        const ElementId bad = m.connect(a, c);
        const auto found = m.check("SM-07");
        REQUIRE(found.size() == 1);
        CHECK(is(found[0], "SM-07.message", {bad, a, c}));
        CHECK_FALSE(found[0].fix);
    }
    SUBCASE("only the transition is misplaced") {
        m.change([&](Transaction& tx) {
            tx.move(t, other);
            return true;
        });
        const auto found = m.check("SM-07");
        REQUIRE(found.size() == 1);
        CHECK(is(found[0], "SM-07.owner", {t}));
        m.fix(found[0]);
        CHECK(m.project.get(t).owner == m.region);
        CHECK(m.check("SM-07").empty());
    }
    SUBCASE("missing ends") {
        const ElementId open = m.connect(a, {});
        m.connect(a, ElementId{999999}); // REF-01
        const ElementId wrong = m.connect(m.region, b);
        const auto found = m.check("SM-07");
        REQUIRE(found.size() == 2);
        CHECK(is(found[0], "SM-07.no_end", {open}));
        CHECK(is(found[1], "SM-07.no_end", {wrong}));
    }
}

TEST_CASE("SM-08: internal transitions") {
    Model m;
    const ElementId a = m.state("A"), b = m.state("B"), choice = m.pseudostate(P::Choice);
    const auto internal = [&](ElementId source, ElementId target) {
        return m.add(K::Transition, m.region, "",
                     TransitionData{source, target, {}, "", "", TransitionKind::Internal});
    };
    internal(a, a);
    CHECK(m.check("SM-08").empty());
    const ElementId between = internal(a, b);
    const ElementId wrong = internal(choice, choice); // not a state
    const auto found = m.check("SM-08");
    REQUIRE(found.size() == 2);
    CHECK(is(found[0], "SM-08.message", {between, a, b}));
    CHECK(is(found[1], "SM-08.message", {wrong, choice, choice}));
    m.fix(found[0]);
    CHECK(m.project.get(between).as<TransitionData>().kind == TransitionKind::External);
    CHECK(m.check("SM-08").size() == 1);
}

TEST_CASE("SM-09: unreachable states") {
    Model m;
    const ElementId a = m.state("A"), b = m.state("B");
    CHECK(m.check("SM-09").empty()); // no initial pseudostate yet: the start is unknown
    const ElementId initial = m.pseudostate(P::Initial);
    m.connect(initial, a);
    auto found = m.check("SM-09");
    REQUIRE(found.size() == 1);
    CHECK(is(found[0], "SM-09.message", {b}));
    CHECK(found[0].severity == Severity::Warning);

    SUBCASE("a cycle does not reach itself") {
        const ElementId c = m.state("C");
        m.connect(b, c);
        m.connect(c, b);
        CHECK(m.check("SM-09").size() == 2);
        m.connect(a, c);
        CHECK(m.check("SM-09").empty());
    }
    SUBCASE("into and out of composite states") {
        const ElementId inner = m.add(K::Region, b);
        const ElementId start = m.pseudostate(P::Initial, inner);
        const ElementId c = m.add(K::State, inner, "C");
        const ElementId final = m.add(K::FinalState, inner);
        m.connect(start, c);
        CHECK(m.check("SM-09").size() == 1); // only the outer one
        m.connect(a, c); // whoever is in C is in B
        found = m.check("SM-09");
        REQUIRE(found.size() == 1);
        CHECK(is(found[0], "SM-09.final", {final}));
        m.connect(c, final);
        CHECK(m.check("SM-09").empty());
    }
    SUBCASE("through an entry point of the state machine") {
        const ElementId entry = m.pseudostate(P::EntryPoint, m.machine);
        m.connect(entry, b);
        CHECK(m.check("SM-09").empty());
    }
}

TEST_CASE("the rules survive damaged models, and their fixes solve the problem") {
    for (unsigned seed = 1; seed <= 60; ++seed) {
        CAPTURE(seed);
        Model m;
        std::mt19937 random(seed);
        const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random()) % n; };
        const auto any = [&] {
            auto it = m.project.elements().begin();
            std::advance(it, static_cast<std::ptrdiff_t>(below(m.project.elements().size())));
            return below(12) == 0 ? ElementId{999999} : it->first;
        };
        for (int i = 0; i < 50; ++i) {
            ElementId owner = any();
            if (!m.project.find(owner))
                owner = m.region;
            switch (below(6)) {
            case 0: m.add(K::State, owner, "S", StateData{"", "", "", any()}); break;
            case 1: m.add(K::Region, owner); break;
            case 2: m.add(K::FinalState, owner); break;
            case 3: m.pseudostate(static_cast<P>(below(10)), below(2) ? m.region : owner); break;
            default:
                m.add(K::Transition, owner, "",
                      TransitionData{any(), any(), {}, below(2) ? "g" : "", "", static_cast<TransitionKind>(below(3))});
            }
        }
        // Every fix removes a finding; none of them runs forever.
        for (int i = 0; i < 200; ++i) {
            const std::vector<Diagnostic> found = validate(m.project, m.registry, {});
            CHECK(std::none_of(found.begin(), found.end(),
                               [](const Diagnostic& d) { return d.messageKey == "rule_common.rule_failed"; }));
            const auto fixable = std::find_if(found.begin(), found.end(),
                                              [](const Diagnostic& d) { return static_cast<bool>(d.fix); });
            if (fixable == found.end())
                break;
            const Project before = m.project;
            m.fix(*fixable);
            CHECK_FALSE(m.project == before);
            REQUIRE(i < 199);
        }
    }
}
