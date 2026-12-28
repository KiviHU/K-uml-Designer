#include "../../core/builder.h"
#include "core/command/model_edits.h"
#include "core/sample.h"
#include "validate/rule.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <random>
#include <set>

using namespace kuml;
using kuml::test::Builder;

namespace {

using K = ElementKind;

const ElementId kMissing{987654};

// The text exists in every language and uses exactly the given placeholders.
void checkTranslated(const std::string& key, const std::vector<std::pair<std::string, std::string>>& args) {
    CAPTURE(key);
    const std::string prefix = "rule_class.";
    REQUIRE(key.starts_with(prefix));
    for (const char* language : {"en", "de", "hu"}) {
        CAPTURE(language);
        std::ifstream in(std::string(KUML_ASSETS_DIR) + "/lang/" + language + "/rule_class.json", std::ios::binary);
        std::string line;
        std::string text;
        while (std::getline(in, line))
            if (line.find('"' + key.substr(prefix.size()) + "\":") != std::string::npos)
                text = line;
        REQUIRE_FALSE(text.empty());
        for (const auto& [name, value] : args) {
            CAPTURE(name);
            CHECK(text.find('{' + name + '}') != std::string::npos);
            CHECK_FALSE(value.empty());
        }
        CHECK(static_cast<std::size_t>(std::count(text.begin(), text.end(), '{')) == args.size());
    }
}

// All problems; checks their texts and that each belongs to an existing element.
std::vector<Diagnostic> check(const Project& project) {
    RuleRegistry registry;
    registerClassRules(registry);
    std::vector<Diagnostic> found = validate(project, registry, {});
    for (const Diagnostic& d : found) {
        checkTranslated(d.messageKey, d.args);
        REQUIRE_FALSE(d.elements.empty());
        CHECK(project.find(d.elements.front()));
    }
    return found;
}

// The only problem of the project.
Diagnostic single(const Project& project, const std::string& rule) {
    const std::vector<Diagnostic> found = check(project);
    REQUIRE(found.size() == 1);
    CHECK(found[0].ruleId == rule);
    return found[0];
}

// The fix solves the problem in one undoable step and is harmless afterwards.
void applyFix(Builder& b, const Diagnostic& d) {
    REQUIRE(d.fix);
    const Project before = b.project;
    {
        Transaction tx(b.project);
        d.fix(tx);
        CHECK(tx.commit(b.stack, "test"));
    }
    CHECK(check(b.project).empty());
    {
        Transaction tx(b.project);
        d.fix(tx);
        CHECK_FALSE(tx.commit(b.stack, "test"));
    }
    const Project after = b.project;
    b.stack.undo(b.project);
    CHECK(b.project == before);
    b.stack.redo(b.project);
    CHECK(b.project == after);
}

ElementId associate(Builder& b, ElementId first, ElementId second, std::string name = {}) {
    return b.change([&](Transaction& tx) { return createAssociation(tx, b.root(), first, second, std::move(name)); });
}

template <class F> void editEnd(Builder& b, ElementId association, std::size_t index, F&& f) {
    b.change([&](Transaction& tx) {
        const ElementId end = tx.project().get(association).as<AssociationData>().memberEnds[index];
        f(tx.edit(end).as<PropertyData>());
        return true;
    });
}

ElementId attribute(Builder& b, ElementId owner, std::string name) {
    return b.add(K::Property, owner, std::move(name));
}

} // namespace

TEST_CASE("the class rules are complete, translated and accept correct projects") {
    RuleRegistry registry;
    registerClassRules(registry);
    std::set<std::string> ids;
    for (const auto& rule : registry.rules()) {
        ids.insert(rule->id());
        checkTranslated(rule->titleKey(), {});
        CHECK(rule->defaultSeverity() == Severity::Error);
    }
    CHECK(ids == std::set<std::string>{"CLS-01", "CLS-02", "CLS-03", "CLS-04", "CLS-05", "CLS-06", "CLS-07", "CLS-08",
                                       "CLS-09"});
    CHECK(check(Project::create()).empty());
    CHECK(check(makeSampleProject()).empty());
}

TEST_CASE("CLS-01: at most one superclass") {
    Builder b;
    const ElementId ship = b.cls("Ship");
    const ElementId vehicle = b.cls("Vehicle");
    b.extend(ship, vehicle);
    b.realize(ship, b.interfaceType("Floating"));
    b.realize(ship, b.interfaceType("Insured"));
    // Interfaces may extend several others.
    const ElementId contract = b.interfaceType("Contract");
    b.extend(contract, b.interfaceType("A"));
    b.extend(contract, b.interfaceType("B"));
    CHECK(check(b.project).empty());

    b.extend(ship, vehicle); // twice the same class is not a second one
    CHECK(check(b.project).empty());

    const ElementId building = b.cls("Building");
    b.extend(ship, building);
    const Diagnostic d = single(b.project, "CLS-01");
    CHECK(d.elements == std::vector<ElementId>{ship, vehicle, building});
    CHECK(d.args[1].second == "Vehicle, Building");
    CHECK_FALSE(d.fix);
}

TEST_CASE("CLS-02: no cycles in generalization") {
    Builder b;
    const ElementId a = b.cls("A");
    const ElementId c = b.cls("C");
    const ElementId d = b.cls("D");
    b.extend(c, a);
    b.extend(d, c);
    CHECK(check(b.project).empty());

    SUBCASE("a longer cycle is one problem, and classes below it are none") {
        b.extend(a, d);
        b.extend(b.cls("Below"), a);
        const Diagnostic found = single(b.project, "CLS-02");
        CHECK(std::set<ElementId>(found.elements.begin(), found.elements.end()) == std::set<ElementId>{a, c, d});
        CHECK(found.elements.size() == 3);
        CHECK(found.messageKey == "rule_class.CLS-02.message");
        CHECK_FALSE(found.fix);
    }
    SUBCASE("a class below itself") {
        b.extend(a, a);
        const Diagnostic found = single(b.project, "CLS-02");
        CHECK(found.messageKey == "rule_class.CLS-02.self");
        CHECK(found.elements == std::vector<ElementId>{a});
        applyFix(b, found);
    }
    SUBCASE("separate cycles are separate problems") {
        b.extend(a, d);
        const ElementId x = b.interfaceType("X");
        const ElementId y = b.interfaceType("Y");
        b.extend(x, y);
        b.extend(y, x);
        const auto found = check(b.project);
        REQUIRE(found.size() == 2);
        CHECK(found[0].ruleId == "CLS-02");
        CHECK(found[1].ruleId == "CLS-02");
    }
}

TEST_CASE("CLS-03: final classes have no subclasses") {
    Builder b;
    const ElementId money = b.cls("Money");
    const ElementId euro = b.cls("Euro");
    const ElementId line = b.extend(euro, money);
    const auto finalize = [&](ElementId id) {
        b.change([&](Transaction& tx) { return tx.edit(id).as<ClassifierData>().isLeaf = true; });
    };
    finalize(euro); // at the bottom it is fine
    CHECK(check(b.project).empty());
    finalize(money);
    const Diagnostic d = single(b.project, "CLS-03");
    CHECK(d.elements == std::vector<ElementId>{euro, money, line});
    CHECK_FALSE(d.fix);
}

TEST_CASE("CLS-04: a part has one owner") {
    Builder b;
    const ElementId house = b.cls("House");
    const ElementId room = b.cls("Room");
    const ElementId rooms = associate(b, house, room);
    editEnd(b, rooms, 1, [](PropertyData& part) {
        part.aggregation = Aggregation::Composite;
        part.multiplicity = Multiplicity{1, std::nullopt}; // many parts are fine
    });
    CHECK(check(b.project).empty());
    editEnd(b, rooms, 0, [](PropertyData& whole) { whole.multiplicity = Multiplicity{0, 1}; });
    CHECK(check(b.project).empty());

    for (const Multiplicity& wrong : {Multiplicity{0, std::nullopt}, Multiplicity{2, 5}}) {
        editEnd(b, rooms, 0, [&](PropertyData& whole) { whole.multiplicity = wrong; });
        const Diagnostic d = single(b.project, "CLS-04");
        CHECK(d.elements.front() == rooms);
        CHECK(d.args[0].second == "House – Room"); // the association has no name
        CHECK(d.args[1].second == "House");
        applyFix(b, d);
        const ElementId whole = b.project.get(rooms).as<AssociationData>().memberEnds[0];
        CHECK(b.project.get(whole).as<PropertyData>().multiplicity == Multiplicity{wrong.lower ? 1U : 0U, 1});
    }

    // Shared parts may have many owners.
    editEnd(b, rooms, 1, [](PropertyData& part) { part.aggregation = Aggregation::Shared; });
    editEnd(b, rooms, 0, [](PropertyData& whole) { whole.multiplicity = Multiplicity{0, std::nullopt}; });
    CHECK(check(b.project).empty());
}

TEST_CASE("CLS-05: only one end is an aggregation") {
    Builder b;
    const ElementId line = associate(b, b.cls("Club"), b.cls("Member"), "belongs to");
    editEnd(b, line, 1, [](PropertyData& end) { end.aggregation = Aggregation::Shared; });
    CHECK(check(b.project).empty());
    editEnd(b, line, 0, [](PropertyData& end) { end.aggregation = Aggregation::Composite; });
    const Diagnostic d = single(b.project, "CLS-05");
    CHECK(d.elements.front() == line);
    CHECK(d.args[0].second == "belongs to");
    CHECK_FALSE(d.fix);
}

TEST_CASE("CLS-06: association ends have types") {
    Builder b;
    const ElementId line = associate(b, b.cls("Teacher"), b.cls("Course"), "teaches");
    CHECK(check(b.project).empty());
    const ElementId end = b.project.get(line).as<AssociationData>().memberEnds[1];

    SUBCASE("unnamed end") {
        editEnd(b, line, 1, [](PropertyData& p) { p.type = {}; });
        const Diagnostic d = single(b.project, "CLS-06");
        CHECK(d.messageKey == "rule_class.CLS-06.message");
        CHECK(d.elements == std::vector<ElementId>{line, end});
    }
    SUBCASE("named end") {
        b.change([&](Transaction& tx) {
            tx.edit(end).name = "courses";
            tx.edit(end).as<PropertyData>().type = {};
            return true;
        });
        CHECK(single(b.project, "CLS-06").messageKey == "rule_class.CLS-06.named");
    }
    SUBCASE("something that is no classifier") {
        editEnd(b, line, 1, [&](PropertyData& p) { p.type = b.project.root(); });
        single(b.project, "CLS-06");
    }
    SUBCASE("no end at all") {
        b.change([&](Transaction& tx) {
            tx.edit(line).as<AssociationData>().memberEnds[1] = {};
            return true;
        });
        CHECK(single(b.project, "CLS-06").messageKey == "rule_class.CLS-06.no_end");
    }
    SUBCASE("a deleted type is the business of REF-01") {
        editEnd(b, line, 1, [](PropertyData& p) { p.type = kMissing; });
        CHECK(check(b.project).empty());
    }
}

TEST_CASE("CLS-07: bounds of a multiplicity") {
    Builder b;
    const ElementId order = b.cls("Order");
    const ElementId items = attribute(b, order, "items");
    const ElementId add = b.op(order, "add");
    const ElementId result = b.param(add, "", {}, ParameterDirection::Return);
    const auto set = [&](ElementId id, Multiplicity m) {
        b.change([&](Transaction& tx) {
            Element& e = tx.edit(id);
            if (e.kind == K::Property)
                e.as<PropertyData>().multiplicity = m;
            else
                e.as<ParameterData>().multiplicity = m;
            return true;
        });
    };
    for (const Multiplicity& good : {Multiplicity{0, 1}, Multiplicity{3, 3}, Multiplicity{7, std::nullopt},
                                     Multiplicity{0, 0}}) {
        set(items, good);
        set(result, good);
        CHECK(check(b.project).empty());
    }
    set(items, {5, 2});
    const Diagnostic d = single(b.project, "CLS-07");
    CHECK(d.elements == std::vector<ElementId>{items});
    CHECK(d.args[1].second == "5..2");
    applyFix(b, d);
    CHECK(b.project.get(items).as<PropertyData>().multiplicity == Multiplicity{2, 5});

    set(result, {1, 0});
    const Diagnostic unnamed = single(b.project, "CLS-07");
    CHECK(unnamed.args[0].second == "add"); // the operation it belongs to
    applyFix(b, unnamed);
}

TEST_CASE("CLS-08: members differ") {
    Builder b;
    const ElementId order = b.cls("Order");
    const ElementId integer = b.primitive("Integer");
    const ElementId text = b.primitive("String");
    attribute(b, order, "total");
    b.op(order, "total"); // another kind of member
    const ElementId first = b.op(order, "add");
    b.param(first, "count", integer);
    const ElementId other = b.op(order, "add");
    b.param(other, "count", text);
    const ElementId list = b.op(order, "add");
    b.add(K::Parameter, list, "counts",
          ParameterData{integer, ParameterDirection::In, Multiplicity{0, std::nullopt}, {}});
    attribute(b, order, "");
    attribute(b, order, ""); // not named yet
    attribute(b, b.cls("Invoice"), "total");
    CHECK(check(b.project).empty());

    SUBCASE("operations, whatever their parameters and results are called") {
        const ElementId copy = b.op(order, "add");
        b.param(copy, "n", integer);
        b.param(copy, "", text, ParameterDirection::Return);
        const Diagnostic d = single(b.project, "CLS-08");
        CHECK(d.messageKey == "rule_class.CLS-08.operation");
        CHECK(d.elements == std::vector<ElementId>{copy, first});
        applyFix(b, d);
        CHECK(b.project.get(copy).name == "add2");
        CHECK(b.project.get(first).name == "add");
    }
    SUBCASE("attributes") {
        attribute(b, order, "total2");
        attribute(b, order, "total");
        const ElementId third = attribute(b, order, "total");
        const Diagnostic d = single(b.project, "CLS-08");
        CHECK(d.messageKey == "rule_class.CLS-08.attribute");
        CHECK(d.elements.size() == 3);
        applyFix(b, d);
        CHECK(b.project.get(third).name == "total4");
    }
    SUBCASE("literals") {
        const ElementId color = b.add(K::Enumeration, b.root(), "Color");
        b.add(K::EnumerationLiteral, color, "red");
        CHECK(check(b.project).empty());
        b.add(K::EnumerationLiteral, color, "red");
        const Diagnostic d = single(b.project, "CLS-08");
        CHECK(d.messageKey == "rule_class.CLS-08.literal");
        applyFix(b, d);
    }
}

TEST_CASE("CLS-09: classes realize interfaces") {
    Builder b;
    const ElementId list = b.cls("List");
    const ElementId iterable = b.interfaceType("Iterable");

    SUBCASE("a realization is right") {
        b.realize(list, iterable);
        CHECK(check(b.project).empty());
    }
    SUBCASE("the fix keeps the lines on the diagrams and what refers to them") {
        const ElementId line = b.extend(list, iterable);
        const ElementId note = b.add(K::Comment, b.root(), {}, CommentData{"why", {line, list}});
        const DiagramId diagram = b.change([&](Transaction& tx) {
            const DiagramId id = tx.createDiagram(DiagramKind::Class, b.root(), "Main").id;
            const ViewId s = tx.addNode(id, list, {}).id;
            const ViewId t = tx.addNode(id, iterable, {}).id;
            tx.addEdge(id, line, s, t).bends = {{5, 5}};
            tx.edit(line).stereotype = "main";
            return id;
        });
        const Diagnostic d = single(b.project, "CLS-09");
        CHECK(d.messageKey == "rule_class.CLS-09.message");
        CHECK(d.elements == std::vector<ElementId>{line, list, iterable});
        applyFix(b, d);
        CHECK_FALSE(b.project.find(line));
        const Diagram& views = b.project.get(diagram);
        REQUIRE(views.edges.size() == 1);
        CHECK(views.edges.begin()->second.bends.size() == 1);
        const Element& created = b.project.get(views.edges.begin()->second.element);
        CHECK(created.kind == K::InterfaceRealization);
        CHECK(created.stereotype == "main");
        CHECK(created.as<RelationshipData>() == RelationshipData{list, iterable});
        CHECK(b.project.get(note).as<CommentData>().annotatedElements == std::vector<ElementId>{created.id, list});
    }
    SUBCASE("an existing realization is not doubled") {
        const ElementId realization = b.realize(list, iterable);
        const ElementId line = b.extend(list, iterable);
        const DiagramId diagram = b.change([&](Transaction& tx) {
            const DiagramId id = tx.createDiagram(DiagramKind::Class, b.root(), "Main").id;
            const ViewId s = tx.addNode(id, list, {}).id;
            const ViewId t = tx.addNode(id, iterable, {}).id;
            tx.addEdge(id, line, s, t);
            tx.addEdge(id, realization, s, t);
            return id;
        });
        applyFix(b, single(b.project, "CLS-09"));
        CHECK(b.project.get(diagram).edges.size() == 1);
        CHECK(b.project.get(diagram).edges.begin()->second.element == realization);
    }
    SUBCASE("an interface cannot inherit from a class") {
        b.extend(iterable, list);
        const Diagnostic d = single(b.project, "CLS-09");
        CHECK(d.messageKey == "rule_class.CLS-09.reversed");
        CHECK(d.args[0].second == "List");
        CHECK_FALSE(d.fix);
    }
}

TEST_CASE("the class rules survive damaged models") {
    // Every reference points anywhere: to nothing, to a wrong kind, to itself.
    std::mt19937 random(7);
    for (int round = 0; round < 40; ++round) {
        Builder b;
        std::vector<ElementId> ids{{}, kMissing, b.root()};
        const std::vector<K> kinds{K::Class, K::Interface, K::Enumeration, K::Property, K::Operation, K::Parameter,
                                   K::Association, K::Generalization, K::InterfaceRealization, K::Comment, K::Lifeline};
        const auto any = [&](const auto& list) { return list[random() % list.size()]; };
        b.change([&](Transaction& tx) {
            for (int i = 0; i < 40; ++i) {
                const ElementId owner = any(ids);
                ids.push_back(tx.create(any(kinds), tx.project().find(owner) ? owner : tx.project().root(),
                                        i % 3 ? "x" : "").id);
            }
            for (const ElementId id : ids) {
                if (!tx.project().find(id))
                    continue;
                Element& e = tx.edit(id);
                if (auto* p = std::get_if<PropertyData>(&e.data))
                    *p = {any(ids), Multiplicity{static_cast<std::uint32_t>(random() % 4), random() % 4}, {},
                          static_cast<Aggregation>(random() % 3), Navigability::Unspecified, any(ids)};
                else if (auto* a = std::get_if<AssociationData>(&e.data))
                    a->memberEnds = {any(ids), any(ids)};
                else if (auto* r = std::get_if<RelationshipData>(&e.data))
                    *r = {any(ids), any(ids)};
            }
            return true;
        });
        RuleRegistry registry;
        registerClassRules(registry);
        for (const Diagnostic& d : validate(b.project, registry, {})) {
            CHECK(d.ruleId.starts_with("CLS-"));
            CHECK(d.messageKey != "rule_common.rule_failed");
            if (d.fix) {
                Transaction tx(b.project); // rolled back
                CHECK_NOTHROW(d.fix(tx));
            }
        }
    }
}

TEST_CASE("the class rules handle a long chain and a large cycle") {
    Builder b;
    constexpr int kClasses = 4000;
    std::vector<ElementId> classes;
    b.change([&](Transaction& tx) {
        for (int i = 0; i < kClasses; ++i)
            classes.push_back(tx.create(K::Class, b.root(), "C" + std::to_string(i)).id);
        for (int i = 0; i + 1 < kClasses; ++i)
            tx.create(K::Generalization, classes[i]).as<RelationshipData>() = {classes[i], classes[i + 1]};
        return true;
    });
    const auto start = std::chrono::steady_clock::now();
    CHECK(check(b.project).empty());
    b.extend(classes.back(), classes.front());
    const Diagnostic d = single(b.project, "CLS-02");
    CHECK(d.elements.size() == kClasses);
    CHECK(d.args[0].second.size() < 100); // not all names
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
}
