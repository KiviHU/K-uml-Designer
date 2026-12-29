#include "../../core/builder.h"
#include "core/sample.h"
#include "validate/rule.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <random>
#include <tuple>

using namespace kuml;
using K = ElementKind;

namespace {

struct ActivityModel : test::Builder {
    RuleRegistry registry;
    ElementId activity;

    ActivityModel() {
        registerActivityRules(registry);
        activity = add(K::Activity, root(), "Fizetés");
    }
    ElementId node(K kind, const char* name = "") { return add(kind, activity, name); }
    ElementId action(const char* name) { return node(K::Action, name); }
    ElementId connect(ElementId source, ElementId target, const char* guard = "", K kind = K::ControlFlow) {
        return add(kind, activity, "", ActivityEdgeData{source, target, guard, ""});
    }
    ElementId objectFlow(ElementId source, ElementId target) { return connect(source, target, "", K::ObjectFlow); }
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
    std::size_t count(K kind) const {
        return static_cast<std::size_t>(std::count_if(project.elements().begin(), project.elements().end(),
                                                      [&](const auto& e) { return e.second.kind == kind; }));
    }
};

bool matches(const Diagnostic& d, const char* key, const std::vector<ElementId>& elements) {
    return d.messageKey == std::string("rule_activity.") + key && d.elements == elements;
}

} // namespace

TEST_CASE("the activity rules are part of the application and have texts") {
    const RuleRegistry all = RuleRegistry::createDefault();
    ActivityModel m;
    REQUIRE(m.registry.rules().size() == 7);
    int number = 0;
    for (const auto& rule : m.registry.rules()) {
        const std::string id = "ACT-0" + std::to_string(++number);
        CHECK(rule->id() == id);
        CHECK(rule->titleKey() == "rule_activity." + id + ".title");
        CHECK(rule->defaultSeverity() == (number == 7 ? Severity::Warning : Severity::Error));
        CHECK(rule->reference().empty() == (number == 7));
        CHECK(std::any_of(all.rules().begin(), all.rules().end(), [&](const auto& r) { return r->id() == id; }));
    }
    for (const char* language : {"en", "de", "hu"}) {
        std::ifstream in(std::string(KUML_ASSETS_DIR) + "/lang/" + language + "/rule_activity.json", std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        for (const char* key :
             {"ACT-01.title", "ACT-01.incoming", "ACT-01.object_flow", "ACT-02.title", "ACT-02.message", "ACT-03.title",
              "ACT-03.message", "ACT-04.title", "ACT-04.merge", "ACT-04.join", "ACT-04.fork", "ACT-05.title",
              "ACT-05.fork", "ACT-05.merge", "ACT-06.title", "ACT-06.message", "ACT-06.owner", "ACT-06.no_end",
              "ACT-07.title", "ACT-07.message"}) {
            CAPTURE(key);
            CHECK(text.find('"' + std::string(key) + "\":") != std::string::npos);
        }
    }
    CHECK(validate(makeSampleProject(), m.registry, {}).empty());
}

TEST_CASE("ACT-01: flows at the initial node") {
    ActivityModel m;
    const ElementId initial = m.node(K::InitialNode), a = m.action("A"), object = m.node(K::ObjectNode, "o");
    m.connect(initial, a);
    m.connect(initial, a); // several are allowed
    CHECK(m.check("ACT-01").empty());
    SUBCASE("none leads into it") {
        const ElementId flow = m.connect(a, initial);
        const auto found = m.check("ACT-01");
        REQUIRE(found.size() == 1);
        CHECK(matches(found[0], "ACT-01.incoming", {flow, initial}));
        CHECK(found[0].args == std::vector<std::pair<std::string, std::string>>{{"activity", "Fizetés"}});
        CHECK_FALSE(found[0].fix);
    }
    SUBCASE("only control flows leave it") {
        const ElementId flow = m.objectFlow(initial, a);
        const auto found = m.check("ACT-01");
        REQUIRE(found.size() == 1);
        CHECK(matches(found[0], "ACT-01.object_flow", {flow, initial}));
        m.fix(found[0]);
        CHECK(m.check("ACT-01").empty());
        CHECK(m.count(K::ControlFlow) == 3);
        CHECK(m.count(K::ObjectFlow) == 0);
    }
    SUBCASE("an object node cannot get a control flow") {
        m.objectFlow(initial, object);
        CHECK_FALSE(m.check("ACT-01").at(0).fix);
    }
}

TEST_CASE("ACT-02: no flow leaves a final node") {
    ActivityModel m;
    const ElementId a = m.action("A");
    for (const K kind : {K::ActivityFinalNode, K::FlowFinalNode}) {
        const ElementId end = m.node(kind);
        m.connect(a, end);
        CHECK(m.check("ACT-02").empty());
        const ElementId flow = m.connect(end, a);
        const auto found = m.check("ACT-02");
        REQUIRE(found.size() == 1);
        CHECK(matches(found[0], "ACT-02.message", {flow, end}));
        m.change([&](Transaction& tx) {
            tx.eraseSubtree(flow);
            return true;
        });
    }
}

TEST_CASE("ACT-03: number of flows at a decision") {
    ActivityModel m;
    const ElementId decision = m.node(K::DecisionNode), a = m.action("A"), b = m.action("B");
    CHECK(m.check("ACT-03").size() == 1); // no flows at all
    m.connect(a, decision);
    CHECK(m.check("ACT-03").size() == 1); // no way out
    m.connect(decision, b);
    CHECK(m.check("ACT-03").empty());
    m.connect(b, decision);
    CHECK(m.check("ACT-03").empty()); // two are allowed
    m.connect(a, decision);
    const auto found = m.check("ACT-03");
    REQUIRE(found.size() == 1);
    CHECK(matches(found[0], "ACT-03.message", {decision}));
    CHECK(found[0].args ==
          std::vector<std::pair<std::string, std::string>>{{"activity", "Fizetés"}, {"incoming", "3"}, {"outgoing", "1"}});
    m.fix(found[0]); // it was meant as a merge
    CHECK(m.count(K::DecisionNode) == 0);
    CHECK(m.count(K::MergeNode) == 1);
    CHECK(validate(m.project, m.registry, {}).empty());
}

TEST_CASE("ACT-04: single flow at merge, join and fork") {
    ActivityModel m;
    const ElementId a = m.action("A"), b = m.action("B");
    for (const auto& [kind, key, counterpart] : {std::tuple{K::MergeNode, "ACT-04.merge", K::DecisionNode},
                                                 std::tuple{K::JoinNode, "ACT-04.join", K::ForkNode},
                                                 std::tuple{K::ForkNode, "ACT-04.fork", K::JoinNode}}) {
        CAPTURE(key);
        const bool fork = kind == K::ForkNode;
        const ElementId node = m.node(kind);
        const auto single = [&](ElementId other) { return fork ? m.connect(other, node) : m.connect(node, other); };
        CHECK(m.check("ACT-04").size() == 1); // none
        single(a);
        CHECK(m.check("ACT-04").empty());
        single(b);
        auto found = m.check("ACT-04");
        REQUIRE(found.size() == 1);
        CHECK(matches(found[0], key, {node}));
        CHECK(found[0].args.back().second == "2");
        CHECK_FALSE(found[0].fix);
        fork ? m.connect(node, a) : m.connect(a, node);
        found = m.check("ACT-04");
        const std::size_t before = m.count(counterpart);
        m.fix(found.at(0)); // now it is clear what was meant
        CHECK(m.count(counterpart) == before + 1);
        CHECK(m.check("ACT-04").empty());
    }
}

TEST_CASE("ACT-05: flows of one kind at fork and merge") {
    for (const auto& [kind, key] : {std::pair{K::ForkNode, "ACT-05.fork"}, std::pair{K::MergeNode, "ACT-05.merge"}}) {
        ActivityModel m;
        const ElementId node = m.node(kind), a = m.action("A"), b = m.action("B"), object = m.node(K::ObjectNode, "o");
        m.connect(a, node);
        m.connect(node, b);
        CHECK(m.check("ACT-05").empty());
        const ElementId wrong = kind == K::ForkNode ? m.objectFlow(node, object) : m.objectFlow(object, node);
        const auto found = m.check("ACT-05");
        REQUIRE(found.size() == 1);
        CHECK(matches(found[0], key, {node, wrong}));
    }
    ActivityModel join; // may be mixed
    const ElementId node = join.node(K::JoinNode);
    join.connect(join.action("A"), node);
    join.objectFlow(join.node(K::ObjectNode, "o"), node);
    CHECK(join.check("ACT-05").empty());
}

TEST_CASE("ACT-06: flows stay within one activity") {
    ActivityModel m;
    const ElementId a = m.action("A"), b = m.action("B");
    const ElementId other = m.add(K::Activity, m.root(), "Más");
    const ElementId far = m.add(K::Action, other, "C");
    const ElementId flow = m.connect(a, b);
    CHECK(m.check("ACT-06").empty());
    SUBCASE("two activities") {
        const ElementId wrong = m.connect(a, far);
        const auto found = m.check("ACT-06");
        REQUIRE(found.size() == 1);
        CHECK(matches(found[0], "ACT-06.message", {wrong, a, far}));
        CHECK_FALSE(found[0].fix);
    }
    SUBCASE("a flow in the wrong place") {
        m.change([&](Transaction& tx) {
            tx.move(flow, other);
            return true;
        });
        const auto found = m.check("ACT-06");
        REQUIRE(found.size() == 1);
        CHECK(matches(found[0], "ACT-06.owner", {flow}));
        m.fix(found[0]);
        CHECK(m.project.get(flow).owner == m.activity);
        CHECK(m.check("ACT-06").empty());
    }
    SUBCASE("a missing end") {
        const ElementId open = m.connect(a, {}), wrong = m.connect(m.cls("X"), a);
        m.connect(a, ElementId{999999}); // REF-01
        const auto found = m.check("ACT-06");
        REQUIRE(found.size() == 2);
        CHECK(matches(found[0], "ACT-06.no_end", {open}));
        CHECK(matches(found[1], "ACT-06.no_end", {wrong}));
    }
}

TEST_CASE("ACT-07: guards at a decision") {
    ActivityModel m;
    const ElementId decision = m.node(K::DecisionNode), a = m.action("A"), b = m.action("B");
    m.connect(decision, a);
    CHECK(m.check("ACT-07").empty()); // nothing to choose
    const ElementId second = m.connect(decision, b);
    CHECK(m.check("ACT-07").size() == 2);
    CHECK_FALSE(m.check("ACT-07")[0].fix); // which one is "else"?
    const ElementId third = m.connect(decision, b, "x > 0");
    m.change([&](Transaction& tx) {
        tx.eraseSubtree(second);
        return true;
    });
    const auto found = m.check("ACT-07");
    REQUIRE(found.size() == 1);
    CHECK(found[0].severity == Severity::Warning);
    CHECK(found[0].args[0] == std::pair<std::string, std::string>{"target", "A"});
    m.fix(found[0]);
    CHECK(m.check("ACT-07").empty());
    CHECK(m.project.get(found[0].elements[0]).as<ActivityEdgeData>().guard == "else");
    CHECK(m.project.get(third).as<ActivityEdgeData>().guard == "x > 0");
    m.connect(decision, a);
    CHECK_FALSE(m.check("ACT-07").at(0).fix); // there is an "else" already
}

TEST_CASE("the activity rules survive cyclic and damaged models") {
    std::mt19937 random(5);
    for (int round = 0; round < 40; ++round) {
        ActivityModel m;
        const ElementId other = m.add(K::Activity, m.root(), "Más");
        std::vector<ElementId> ids{ElementId{}, ElementId{999999}, m.root(), m.activity, other};
        const auto any = [&] { return ids[random() % ids.size()]; };
        const K kinds[]{K::Action, K::CallOperationAction, K::ObjectNode, K::ActivityParameterNode, K::InitialNode,
                        K::ActivityFinalNode, K::FlowFinalNode, K::DecisionNode, K::MergeNode, K::ForkNode, K::JoinNode,
                        K::ActivityPartition, K::ControlFlow, K::ObjectFlow};
        for (int i = 0; i < 60; ++i) {
            const K kind = kinds[random() % std::size(kinds)];
            const ElementId owner = m.project.find(any()) ? m.activity : m.root();
            const ElementId id = m.add(kind, owner, "");
            ids.push_back(id);
            m.change([&](Transaction& tx) {
                if (auto* flow = std::get_if<ActivityEdgeData>(&tx.edit(id).data))
                    *flow = {any(), any(), random() % 2 ? "g" : "", ""}; // also itself
                if (auto* action = std::get_if<ActionData>(&tx.edit(id).data))
                    action->operation = any();
                return true;
            });
        }
        for (const Diagnostic& d : validate(m.project, m.registry, {})) {
            CHECK_FALSE(d.elements.empty());
            if (d.fix)
                m.change([&](Transaction& tx) {
                    d.fix(tx); // others may have changed the same elements before
                    return true;
                });
        }
        validate(m.project, m.registry, {});
    }
}
