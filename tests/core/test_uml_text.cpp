#include "core/query/query.h"
#include "core/query/uml_text.h"
#include "core/sample.h"

#include "builder.h"

#include <doctest/doctest.h>

#include <random>
#include <string>

using namespace kuml;
using test::Builder;

namespace {

constexpr auto kUnlimited = std::nullopt;

Multiplicity multiplicity(const char* text) {
    const auto result = parseMultiplicity(text);
    REQUIRE(result);
    return *result.value;
}

template <class T>
void checkProblem(const UmlTextResult<T>& result, UmlTextError error, std::size_t position, const std::string& detail = {}) {
    REQUIRE_FALSE(result);
    CHECK(result.problem.error == error);
    CHECK(result.problem.position == position);
    CHECK(result.problem.detail == detail);
}

} // namespace

TEST_CASE("multiplicities are read or refused with a reason") {
    CHECK(multiplicity("1") == Multiplicity{1, 1});
    CHECK(multiplicity("0..1") == Multiplicity{0, 1});
    CHECK(multiplicity("*") == Multiplicity{0, kUnlimited});
    CHECK(multiplicity(" 1 .. * ") == Multiplicity{1, kUnlimited});
    CHECK(multiplicity("2..5") == Multiplicity{2, 5});
    CHECK(multiplicity("0") == Multiplicity{0, 0});
    CHECK(multiplicity("4294967295") == Multiplicity{4294967295U, 4294967295U});

    using E = UmlTextError;
    checkProblem(parseMultiplicity(""), E::MultiplicityExpected, 0);
    checkProblem(parseMultiplicity("many"), E::MultiplicityExpected, 0);
    checkProblem(parseMultiplicity("-1"), E::MultiplicityExpected, 0);
    checkProblem(parseMultiplicity("1.."), E::MultiplicityExpected, 3);
    checkProblem(parseMultiplicity("5..2"), E::BoundsReversed, 0);
    checkProblem(parseMultiplicity("*..5"), E::LowerBoundUnlimited, 0);
    checkProblem(parseMultiplicity("*..*"), E::LowerBoundUnlimited, 0);
    checkProblem(parseMultiplicity("4294967296"), E::NumberTooLarge, 0);
    checkProblem(parseMultiplicity("1..99999999999999999999999"), E::NumberTooLarge, 3);
    checkProblem(parseMultiplicity("1..2..3"), E::UnexpectedText, 4, ".");
    checkProblem(parseMultiplicity("1,2"), E::UnexpectedText, 1, ",");
}

TEST_CASE("the examples of 9.5.5 and 9.6.5 are read") {
    const auto area = parseProperty("/area: Integer {readOnly}");
    REQUIRE(area);
    CHECK(area.value->isDerived);
    CHECK(area.value->isReadOnly);
    CHECK(area.value->name == "area");
    CHECK(area.value->type == "Integer");
    CHECK_FALSE(area.value->visibility);

    const auto size = parseProperty("+size: Integer[0..1]");
    REQUIRE(size);
    CHECK(size.value->visibility == Visibility::Public);
    CHECK(size.value->multiplicity == Multiplicity{0, 1});
    CHECK(parseProperty("height: Integer = 5").value->defaultValue == "5");

    const auto window = parseOperation("+createWindow (location: Coordinates, container: Container [0..1]): Window");
    REQUIRE(window);
    CHECK(window.value->name == "createWindow");
    CHECK(window.value->returnType == "Window");
    REQUIRE(window.value->parameters.size() == 2);
    CHECK(window.value->parameters[1].name == "container");
    CHECK(window.value->parameters[1].multiplicity == Multiplicity{0, 1});
    CHECK(parseOperation("-hide ()").value->visibility == Visibility::Private);
    CHECK(parseOperation("display").value->parameters.empty()); // the list may be suppressed
}

TEST_CASE("default values are expressions of any form") {
    const auto value = [](const char* text) {
        const auto p = parseProperty(text);
        REQUIRE(p);
        return p.value->defaultValue;
    };
    CHECK(value("a = {1, 2}") == "{1, 2}");
    CHECK(value("a = f(x) {ordered, nonunique}") == "f(x)");
    CHECK(value("a = {ordered}") == "{ordered}"); // there is no other value
    CHECK(value("a : T = \"{\" {readOnly}") == "\"{\"");

    const auto op = parseOperation("f(a : String = \"x, y)\", b = g(1, 2), c = don't, inout d : Map<K, V> = [1, 2])");
    REQUIRE(op);
    REQUIRE(op.value->parameters.size() == 4);
    CHECK(op.value->parameters[0].defaultValue == "\"x, y)\"");
    CHECK(op.value->parameters[1].defaultValue == "g(1, 2)");
    CHECK(op.value->parameters[2].defaultValue == "don't");
    CHECK(op.value->parameters[3].direction == ParameterDirection::InOut);
    CHECK(op.value->parameters[3].type == "Map<K, V>");
}

TEST_CASE("a direction needs a name behind it") {
    CHECK(parseParameter("out x : T").value->direction == ParameterDirection::Out);
    CHECK(parseParameter("in x").value->name == "x");
    for (const char* text : {"out : T", "out", "output : T", "out = 1"}) {
        CAPTURE(text);
        const auto p = parseParameter(text);
        REQUIRE(p);
        CHECK(p.value->direction == ParameterDirection::In);
        CHECK(p.value->name.starts_with("out"));
    }
}

TEST_CASE("problems are reported where they are") {
    using E = UmlTextError;
    checkProblem(parseProperty(""), E::NameExpected, 0);
    checkProblem(parseProperty("+ "), E::NameExpected, 2);
    checkProblem(parseProperty("a :"), E::TypeExpected, 3);
    checkProblem(parseProperty("a : = 1"), E::TypeExpected, 4);
    checkProblem(parseProperty("a : T ="), E::DefaultExpected, 7);
    checkProblem(parseProperty("a : T[1"), E::ClosingExpected, 7, "]");
    checkProblem(parseProperty("a : T[]"), E::MultiplicityExpected, 6);
    checkProblem(parseProperty("a : T[3..1]"), E::BoundsReversed, 6);
    checkProblem(parseProperty("a : List<T"), E::ClosingExpected, 10, ">");
    checkProblem(parseProperty("a : b : c"), E::UnexpectedText, 6, ":");
    checkProblem(parseProperty("get()"), E::UnexpectedText, 3, "(");
    checkProblem(parseProperty("a : T {fast}"), E::UnknownModifier, 7, "fast");
    checkProblem(parseProperty("a : T {ordered, subsets b}"), E::UnsupportedModifier, 16, "subsets b");
    checkProblem(parseProperty("a : T = 1 {id}"), E::UnsupportedModifier, 11, "id");
    checkProblem(parseProperty("a : T {ordered"), E::ClosingExpected, 14, "}");
    checkProblem(parseProperty("a : T[1] é"), E::UnexpectedText, 9, "é");
    checkProblem(parseOperation("()"), E::NameExpected, 0);
    checkProblem(parseOperation("f(a"), E::ClosingExpected, 3, ")");
    checkProblem(parseOperation("f(a, )"), E::NameExpected, 5);
    checkProblem(parseOperation("f(,)"), E::NameExpected, 2);
    checkProblem(parseOperation("f() :"), E::TypeExpected, 5);
    checkProblem(parseOperation("f() x"), E::UnexpectedText, 4, "x");
    checkProblem(parseOperation("f(a {ordered})"), E::UnsupportedModifier, 5, "ordered");
}

TEST_CASE("arguments are split at the top level") {
    using Texts = std::vector<std::string>;
    CHECK(splitArguments("  ").empty());
    CHECK(splitArguments("1") == Texts{"1"});
    CHECK(splitArguments("f(1, 2), \"a, b\" , c") == Texts{"f(1, 2)", "\"a, b\"", "c"});
    CHECK(splitArguments("a,,b") == Texts{"a", "", "b"});
    CHECK(splitArguments("a), b") == Texts{"a)", "b"});
}

TEST_CASE("every attribute and operation of the sample survives text and back") {
    Project project = makeSampleProject();
    const Project before = project;
    CommandStack stack;
    for (const auto& [id, element] : before.elements()) {
        const std::string text = toUmlText(before, id);
        CAPTURE(text);
        Transaction tx(project);
        if (element.kind == ElementKind::Property) {
            const auto parsed = parseProperty(text);
            REQUIRE(parsed);
            CHECK(openTypes(project, id, *parsed.value).empty());
            applyUmlText(tx, id, *parsed.value);
        } else if (element.kind == ElementKind::Operation) {
            const auto parsed = parseOperation(text);
            REQUIRE(parsed);
            CHECK(openTypes(project, id, *parsed.value).empty());
            applyUmlText(tx, id, *parsed.value);
        }
        CHECK_FALSE(tx.commit(stack, "test")); // nothing changed
    }
    CHECK(project == before);
}

TEST_CASE("random data survives text and back") {
    std::mt19937 random(7);
    const auto below = [&](std::uint32_t n) { return static_cast<std::uint32_t>(random() % n); };
    Builder b;
    const std::vector<ElementId> types{{}, b.primitive("String"), b.primitive("Integer"), b.cls("Map<K, V>"), b.cls("Két szó")};
    const std::vector<std::string> names{"a", "order number", "ár", "in", "out", "x1", "_y"};
    const std::vector<std::string> values{"", "", "0", "\"a, b\"", "f(1, 2)", "{1, 2}", "a = b", "x[1]", "'('"};
    const auto range = [&]() -> std::optional<Multiplicity> {
        if (below(2))
            return std::nullopt;
        const std::uint32_t lower = below(4);
        return below(2) ? Multiplicity{lower, kUnlimited} : Multiplicity{lower, lower + below(3)};
    };
    const ElementId owner = b.cls("Owner");
    for (int round = 0; round < 3000; ++round) {
        Transaction tx(b.project); // rolled back at the end of each round
        Element& a = tx.create(ElementKind::Property, owner, names[below(7)]);
        a.visibility = static_cast<Visibility>(below(4));
        PropertyData data;
        data.type = types[below(5)];
        data.multiplicity = range();
        data.defaultValue = values[below(9)];
        data.isDerived = below(2);
        data.isReadOnly = below(2);
        data.isOrdered = below(2);
        data.isUnique = below(2);
        a.data = data;
        const Element attribute = a;

        Element& o = tx.create(ElementKind::Operation, owner, names[below(7)]);
        o.visibility = static_cast<Visibility>(below(4));
        o.as<OperationData>().isQuery = below(2);
        const ElementId operation = o.id;
        for (std::uint32_t i = below(4); i > 0; --i)
            tx.create(ElementKind::Parameter, operation, names[below(7)]).data =
                ParameterData{types[below(5)], static_cast<ParameterDirection>(below(3)), range(), values[below(9)]};
        if (below(2))
            tx.create(ElementKind::Parameter, operation).data =
                ParameterData{types[1 + below(4)], ParameterDirection::Return, range(), {}};

        // Into the element itself, and into an empty one.
        const Project before = tx.project();
        for (const bool fresh : {false, true}) {
            const std::string text = toUmlText(before, attribute.id);
            CAPTURE(text);
            const auto parsed = parseProperty(text);
            REQUIRE(parsed);
            const ElementId target = fresh ? tx.create(ElementKind::Property, owner).id : attribute.id;
            applyUmlText(tx, target, *parsed.value);
            const Element& now = tx.project().get(target);
            CHECK(now.name == attribute.name);
            CHECK(now.visibility == attribute.visibility);
            CHECK(now.data == attribute.data);
        }
        for (const bool fresh : {false, true}) {
            const std::string text = toUmlText(before, operation);
            CAPTURE(text);
            const auto parsed = parseOperation(text);
            REQUIRE(parsed);
            const ElementId target = fresh ? tx.create(ElementKind::Operation, owner).id : operation;
            applyUmlText(tx, target, *parsed.value);
            const Project& now = tx.project();
            CHECK(toUmlText(now, target) == text);
            CHECK(now.get(target).data == before.get(operation).data);
            REQUIRE(now.get(target).children.size() == before.get(operation).children.size());
            for (std::size_t i = 0; i < now.get(target).children.size(); ++i) {
                const Element& was = before.get(before.get(operation).children[i]);
                const Element& is = now.get(now.get(target).children[i]);
                CHECK(is.name == was.name);
                CHECK(is.data == was.data);
                CHECK((fresh || is.id == was.id));
            }
        }
    }
}

TEST_CASE("random input never crashes and problems stay inside the text") {
    std::mt19937 random(11);
    const std::string alphabet = "+-#~/ :=[]{}(),.*0129ab<>\"'\\\t\n\xC3\xA9\xFF" + std::string(1, '\0');
    const std::vector<std::string> pieces{"+ name : String", "[0..1]", "= 5", "{readOnly, ordered}", "in x", "out", "..", "::",
                                          "f(a : T, b)", "{query}", "{subsets a}", "99999999999"};
    for (int round = 0; round < 60000; ++round) {
        std::string text;
        for (auto n = random() % 12; n > 0; --n) {
            if (random() % 3)
                text += alphabet[random() % alphabet.size()];
            else
                text += pieces[random() % pieces.size()];
        }
        const auto inside = [&](const auto& result) {
            if (!result && result.problem.position > text.size())
                FAIL_CHECK(text);
        };
        inside(parseMultiplicity(text));
        inside(parseProperty(text));
        inside(parseParameter(text));
        inside(parseOperation(text));
        splitArguments(text);
    }
}

TEST_CASE("parameters keep their identity when an operation is retyped") {
    Builder b;
    const ElementId op = b.op(b.cls("A"), "f");
    const ElementId x = b.param(op, "x", b.primitive("String"));
    const ElementId y = b.param(op, "y", b.primitive("Integer"));
    b.change([&](Transaction& tx) {
        tx.edit(x).documentation = "about x";
        return 0;
    });
    const auto apply = [&](const char* text) {
        return b.change([&](Transaction& tx) {
            applyUmlText(tx, op, *parseOperation(text).value);
            return tx.project().get(op).children;
        });
    };
    CHECK(apply("+ f(y : Integer, x : String)") == std::vector{y, x});
    CHECK(apply("+ f(y : Integer, renamed : String)") == std::vector{y, x});
    CHECK(b.project.get(x).documentation == "about x");
    const auto children = apply("+ g(new : Real, renamed : String) : Boolean");
    REQUIRE(children.size() == 3);
    CHECK(children[0] == y);
    CHECK(children[1] == x);
    CHECK(children[2] == returnParameter(b.project, op));
    CHECK(apply("g()").empty());
}

TEST_CASE("type names are resolved, or listed as open") {
    Builder b;
    const ElementId a = b.add(ElementKind::Package, b.root(), "a");
    const ElementId c = b.add(ElementKind::Package, b.root(), "b");
    const ElementId first = b.add(ElementKind::Class, a, "Item");
    const ElementId second = b.add(ElementKind::Class, c, "Item");
    b.add(ElementKind::UseCase, c, "Buy");
    const ElementId attribute = b.add(ElementKind::Property, b.cls("Order"), "item", PropertyData{second});
    CHECK(typesNamed(b.project, "Item").size() == 2);
    CHECK(typesNamed(b.project, "a::Item") == std::vector{first});
    CHECK(typesNamed(b.project, "Buy").empty()); // not a type
    CHECK(typesNamed(b.project, "").empty());
    CHECK(typesNamed(b.project, "a::").empty());

    CHECK(openTypes(b.project, attribute, *parseProperty("renamed : Item").value).empty());
    const auto open = openTypes(b.project, {}, *parseOperation("f(a : Item, b : Item, c : int) : int").value);
    REQUIRE(open.size() == 2);
    CHECK(open[0].name == "Item");
    CHECK(open[0].candidates == std::vector{first, second});
    CHECK(open[1].candidates.empty());

    const auto typeAfter = [&](const char* text, const TypeAnswers& answers) {
        Transaction tx(b.project);
        applyUmlText(tx, attribute, *parseProperty(text).value, answers);
        return tx.project().get(attribute).as<PropertyData>().type;
    };
    CHECK(typeAfter("item : Item", {}) == second);
    CHECK(typeAfter("item : a::Item", {}) == first);
    CHECK(typeAfter("item : Thing", {{"Thing", first}}) == first);
    CHECK_FALSE(typeAfter("item : Thing", {}));
}
