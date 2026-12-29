#include "../../core/builder.h"
#include "core/command/model_edits.h"
#include "core/sample.h"
#include "validate/rule.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <random>
#include <set>

using namespace kuml;
using kuml::test::Builder;

namespace {

using K = ElementKind;
using Ids = std::vector<ElementId>;

const ElementId kNowhere{987654};

// The text exists in every language and uses exactly the given placeholders.
void checkTranslated(const std::string& key, const std::vector<std::pair<std::string, std::string>>& args) {
    CAPTURE(key);
    const std::string prefix = "rule_usecase.";
    REQUIRE(key.starts_with(prefix));
    for (const char* language : {"en", "de", "hu"}) {
        CAPTURE(language);
        std::ifstream in(std::string(KUML_ASSETS_DIR) + "/lang/" + language + "/rule_usecase.json", std::ios::binary);
        std::string line, text;
        while (std::getline(in, line))
            if (line.find('"' + key.substr(prefix.size()) + "\":") != std::string::npos)
                text = line;
        REQUIRE_FALSE(text.empty());
        for (const auto& [name, value] : args) {
            CHECK(text.find('{' + name + '}') != std::string::npos);
            CHECK_FALSE(value.empty());
        }
        CHECK(static_cast<std::size_t>(std::count(text.begin(), text.end(), '{')) == args.size());
    }
}

std::vector<Diagnostic> check(const Project& project) {
    RuleRegistry registry;
    registerUseCaseRules(registry);
    std::vector<Diagnostic> found = validate(project, registry, {});
    for (const Diagnostic& d : found) {
        checkTranslated(d.messageKey, d.args);
        REQUIRE_FALSE(d.elements.empty());
        CHECK(project.find(d.elements.front()));
    }
    return found;
}

Diagnostic single(const Project& project, const std::string& message) {
    const std::vector<Diagnostic> found = check(project);
    REQUIRE(found.size() == 1);
    CHECK(found[0].messageKey == "rule_usecase." + message);
    CHECK(found[0].messageKey.find(found[0].ruleId) != std::string::npos);
    return found[0];
}

// The fix solves the problem in one undoable step and is harmless afterwards.
void applyFix(Builder& b, const Diagnostic& d) {
    REQUIRE(d.fix);
    const Project before = b.project;
    for (const bool first : {true, false}) {
        Transaction tx(b.project);
        d.fix(tx);
        CHECK(tx.commit(b.stack, "test") == first);
        CHECK(check(b.project).empty());
    }
    const Project after = b.project;
    b.stack.undo(b.project);
    CHECK(b.project == before);
    b.stack.redo(b.project);
    CHECK(b.project == after);
}

ElementId useCase(Builder& b, std::string name, Ids subjects = {}) {
    return b.add(K::UseCase, b.root(), std::move(name), UseCaseData{std::move(subjects)});
}
ElementId include(Builder& b, ElementId from, ElementId to) {
    return b.add(K::Include, from, {}, RelationshipData{from, to});
}
ElementId associate(Builder& b, ElementId first, ElementId second) {
    return b.change([&](Transaction& tx) { return createAssociation(tx, b.root(), first, second); });
}

} // namespace

TEST_CASE("the use case rules are complete, translated and accept correct projects") {
    RuleRegistry registry;
    registerUseCaseRules(registry);
    std::set<std::string> ids;
    for (const auto& rule : registry.rules()) {
        ids.insert(rule->id());
        checkTranslated(rule->titleKey(), {});
        CHECK(rule->reference().starts_with("18.2."));
        CHECK(rule->defaultSeverity() == Severity::Error);
    }
    CHECK(ids == std::set<std::string>{"UC-01", "UC-02", "UC-03", "UC-04"});
    CHECK(check(Project::create()).empty());
    CHECK(check(makeSampleProject()).empty());
}

TEST_CASE("UC-01: actors and use cases have a name") {
    Builder b;
    b.add(K::Actor, b.root(), "User");
    useCase(b, "Buy");
    b.cls("");
    CHECK(check(b.project).empty());
    SUBCASE("actor") {
        const ElementId id = b.add(K::Actor, b.root(), "");
        const Diagnostic d = single(b.project, "UC-01.actor");
        CHECK(d.elements == Ids{id});
        CHECK_FALSE(d.fix);
    }
    SUBCASE("use case with a blank name") {
        useCase(b, " \t");
        single(b.project, "UC-01.usecase");
    }
}

TEST_CASE("UC-02: includes form no cycle") {
    Builder b;
    const ElementId a = useCase(b, "A"), c = useCase(b, "C"), d = useCase(b, "D"), e = useCase(b, "E");
    include(b, a, c);
    include(b, c, d);
    include(b, a, d); // two ways to the same one are fine
    include(b, e, a);
    CHECK(check(b.project).empty());
    SUBCASE("a longer cycle is one problem, without those that only lead to it") {
        include(b, d, a);
        const Diagnostic found = single(b.project, "UC-02.message");
        CHECK(found.elements == Ids{a, c, d});
        CHECK(found.args[0].second == "A, C, D");
        CHECK_FALSE(found.fix);
    }
    SUBCASE("separate cycles") {
        include(b, d, c);
        include(b, a, e);
        CHECK(check(b.project).size() == 2);
    }
    SUBCASE("a use case that includes itself") {
        include(b, d, d);
        const Diagnostic found = single(b.project, "UC-02.self");
        CHECK(found.elements == Ids{d});
        applyFix(b, found);
    }
}

TEST_CASE("UC-02 handles a long chain") {
    Builder b;
    Ids ids;
    b.change([&](Transaction& tx) {
        for (int i = 0; i < 4000; ++i)
            ids.push_back(tx.create(K::UseCase, b.root(), "U" + std::to_string(i)).id);
        for (std::size_t i = 0; i + 1 < ids.size(); ++i)
            tx.create(K::Include, ids[i]).as<RelationshipData>() = {ids[i], ids[i + 1]};
        return true;
    });
    CHECK(check(b.project).empty());
    include(b, ids.back(), ids.front());
    const Diagnostic d = single(b.project, "UC-02.message");
    CHECK(d.elements.size() == ids.size());
    CHECK(d.args[0].second.size() < 100);
}

TEST_CASE("UC-03: use cases of one subject are not associated") {
    Builder b;
    const ElementId shop = b.cls("Shop"), bank = b.cls("Bank");
    const ElementId buy = useCase(b, "Buy", {shop}), pay = useCase(b, "Pay", {bank});
    const ElementId user = b.add(K::Actor, b.root(), "User");
    associate(b, user, buy);
    associate(b, buy, pay); // of different subjects
    associate(b, useCase(b, "X"), useCase(b, "Y")); // of none
    CHECK(check(b.project).empty());

    const ElementId browse = useCase(b, "Browse", {bank, shop});
    const ElementId line = associate(b, buy, browse);
    const Diagnostic d = single(b.project, "UC-03.message");
    CHECK(d.elements == Ids{line, buy, browse, shop});
    CHECK(d.args[2].second == "Shop");
    CHECK_FALSE(d.fix);
}

TEST_CASE("UC-04: an extend names extension points of the extended use case") {
    Builder b;
    const ElementId base = useCase(b, "Base"), extra = useCase(b, "Extra");
    const ElementId point = b.add(K::ExtensionPoint, base, "selection");
    const ElementId foreign = b.add(K::ExtensionPoint, extra, "own");
    const ElementId line = b.add(K::Extend, extra, {}, ExtendData{extra, base, {}, {point}});
    CHECK(check(b.project).empty());
    const auto set = [&](Ids points) {
        b.change([&](Transaction& tx) {
            tx.edit(line).as<ExtendData>().extensionPoints = std::move(points);
            return true;
        });
    };
    const auto points = [&] { return b.project.get(line).as<ExtendData>().extensionPoints; };

    SUBCASE("none, with one to choose") {
        set({});
        applyFix(b, single(b.project, "UC-04.none"));
        CHECK(points() == Ids{point});
    }
    SUBCASE("none, with several to choose") {
        b.add(K::ExtensionPoint, base, "other");
        set({});
        CHECK_FALSE(single(b.project, "UC-04.none").fix);
    }
    SUBCASE("a foreign one") {
        set({foreign});
        const Diagnostic d = single(b.project, "UC-04.message");
        CHECK(d.elements == Ids{line, base, foreign});
        CHECK(d.args[2].second == "own");
        applyFix(b, d);
        CHECK(points() == Ids{point});
    }
    SUBCASE("a foreign one among others") {
        b.add(K::ExtensionPoint, base, "other");
        set({foreign, point});
        applyFix(b, single(b.project, "UC-04.message"));
        CHECK(points() == Ids{point});
    }
    SUBCASE("a deleted one is the business of REF-01") {
        set({kNowhere});
        CHECK(check(b.project).empty());
    }
}

TEST_CASE("the use case rules survive damaged models") {
    std::mt19937 random(11);
    for (int round = 0; round < 60; ++round) {
        Builder b;
        Ids ids{{}, kNowhere, b.root()};
        const std::vector<K> kinds{K::Actor, K::UseCase, K::UseCase, K::ExtensionPoint, K::Include, K::Include,
                                   K::Extend, K::Class, K::Association, K::Property};
        const auto any = [&](const auto& list) { return list[random() % list.size()]; };
        b.change([&](Transaction& tx) {
            for (int i = 0; i < 40; ++i) {
                const ElementId owner = any(ids);
                ids.push_back(
                    tx.create(any(kinds), tx.project().find(owner) ? owner : b.root(), i % 3 ? "x" : "").id);
            }
            for (const ElementId id : ids) {
                if (!tx.project().find(id))
                    continue;
                Element& e = tx.edit(id);
                if (auto* p = std::get_if<PropertyData>(&e.data))
                    p->type = any(ids);
                else if (auto* a = std::get_if<AssociationData>(&e.data))
                    a->memberEnds = {any(ids), any(ids)};
                else if (auto* r = std::get_if<RelationshipData>(&e.data))
                    *r = {any(ids), any(ids)};
                else if (auto* u = std::get_if<UseCaseData>(&e.data))
                    u->subjects = {any(ids), any(ids)};
                else if (auto* x = std::get_if<ExtendData>(&e.data))
                    *x = {any(ids), any(ids), {}, {any(ids), any(ids)}};
            }
            return true;
        });
        for (const Diagnostic& d : check(b.project)) {
            CHECK(d.ruleId.starts_with("UC-"));
            if (d.fix) {
                Transaction tx(b.project); // rolled back
                CHECK_NOTHROW(d.fix(tx));
            }
        }
    }
}
