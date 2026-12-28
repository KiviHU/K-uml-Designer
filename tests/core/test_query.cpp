#include "builder.h"
#include "core/query/hierarchy.h"
#include "core/query/query.h"
#include "core/sample.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;
using V = Visibility;
using Ids = std::vector<ElementId>;

namespace {
constexpr ElementId kDangling{999999};
}

TEST_CASE("generals are listed nearest first and once") {
    Builder b;
    const ElementId top = b.cls("Top"), left = b.cls("Left"), right = b.cls("Right"), bottom = b.cls("Bottom");
    b.extend(bottom, left);
    b.extend(bottom, right);
    b.extend(bottom, right); // drawn twice
    b.extend(left, top);
    b.extend(right, top);
    b.extend(bottom, kDangling);
    b.extend(bottom, {});
    CHECK(directGenerals(b.project, bottom) == Ids{left, right});
    CHECK(allGenerals(b.project, bottom) == Ids{left, right, top});
    CHECK(allGenerals(b.project, top).empty());
    CHECK(allGenerals(b.project, kDangling).empty());
    CHECK(allGenerals(b.project, {}).empty());
}

TEST_CASE("cyclic generalization ends, and shows that a class is its own ancestor") {
    Builder b;
    const ElementId one = b.cls("A"), two = b.cls("B"), below = b.cls("C"), self = b.cls("D");
    b.extend(one, two);
    b.extend(two, one);
    b.extend(below, one);
    b.extend(self, self);
    CHECK(allGenerals(b.project, one) == Ids{two, one});
    CHECK(allGenerals(b.project, below) == Ids{one, two}); // not itself on the cycle
    CHECK(allGenerals(b.project, self) == Ids{self});

    const ElementId a = b.op(one, "f"), c = b.op(two, "f"), g = b.op(two, "g", V::Protected);
    CHECK(accessibleOperations(b.project, {}, one) == Ids{a});
    CHECK(accessibleOperations(b.project, {}, two) == Ids{c});
    CHECK(accessibleOperations(b.project, below, below) == Ids{a, g});
    CHECK(accessibleOperations(b.project, self, self).empty());
}

TEST_CASE("supertypes include the interfaces of ancestors and their parents") {
    Builder b;
    const ElementId base = b.cls("Base"), derived = b.cls("Derived");
    const ElementId contract = b.interfaceType("I"), parent = b.interfaceType("J");
    b.extend(derived, base);
    b.realize(base, contract);
    b.extend(contract, parent);
    b.extend(parent, contract);
    CHECK(Hierarchy(b.project).allSupertypes(derived) == Ids{base, contract, parent});
    CHECK(Hierarchy(b.project).allSupertypes(contract) == Ids{parent});
}

TEST_CASE("visibility of own and inherited operations") {
    Builder b;
    const ElementId package = b.add(K::Package, b.root(), "shop");
    const ElementId nested = b.add(K::Package, package, "inner");
    const ElementId base = b.add(K::Class, package, "Base");
    const ElementId receiver = b.add(K::Class, nested, "Receiver");
    b.extend(receiver, base);
    const ElementId pub = b.op(base, "pub", V::Public), pro = b.op(base, "pro", V::Protected);
    const ElementId pac = b.op(base, "pac", V::Package), pri = b.op(base, "pri", V::Private);
    const ElementId ownPub = b.op(receiver, "ownPub", V::Public), ownPro = b.op(receiver, "ownPro", V::Protected);
    const ElementId ownPac = b.op(receiver, "ownPac", V::Package), ownPri = b.op(receiver, "ownPri", V::Private);
    const auto from = [&](ElementId sender) { return accessibleOperations(b.project, sender, receiver); };

    SUBCASE("the receiver itself: everything but what is private to the base") {
        CHECK(from(receiver) == Ids{ownPub, ownPro, ownPac, ownPri, pub, pro});
    }
    SUBCASE("the owner of the inherited operations") {
        CHECK(from(base) == Ids{ownPub, pub, pro, pac, pri});
    }
    SUBCASE("a sibling sees protected operations of the common base only") {
        const ElementId sibling = b.cls("Sibling");
        b.extend(sibling, base);
        CHECK(from(sibling) == Ids{ownPub, pub, pro});
    }
    SUBCASE("a descendant of the receiver") {
        const ElementId middle = b.cls("Middle"), low = b.cls("Low");
        b.extend(middle, receiver);
        b.extend(low, middle);
        CHECK(from(low) == Ids{ownPub, ownPro, pub, pro});
    }
    SUBCASE("package visibility depends on the package of the owner") {
        CHECK(from(b.add(K::Class, package, "P")) == Ids{ownPub, pub, pac});
        CHECK(from(b.add(K::Class, nested, "N")) == Ids{ownPub, ownPac, pub});
        const ElementId outer = b.add(K::Class, package, "Outer");
        CHECK(from(b.add(K::Class, outer, "InnerClass")) == Ids{ownPub, pub, pac});
    }
    SUBCASE("strangers, unknown and missing senders see public ones") {
        CHECK(from(b.cls("Stranger")) == Ids{ownPub, pub});
        CHECK(from({}) == Ids{ownPub, pub});
        CHECK(from(kDangling) == Ids{ownPub, pub});
    }
    SUBCASE("no receiver") {
        CHECK(accessibleOperations(b.project, receiver, {}).empty());
        CHECK(accessibleOperations(b.project, receiver, kDangling).empty());
    }
}

TEST_CASE("overridden operations appear once") {
    Builder b;
    const ElementId integer = b.primitive("Integer"), string = b.primitive("String");
    const ElementId base = b.cls("Base"), derived = b.cls("Derived"), contract = b.interfaceType("I");
    b.extend(derived, base);
    const ElementId baseF = b.op(base, "f");
    b.param(baseF, "x", integer);
    const ElementId derivedF = b.op(derived, "f");
    b.param(derivedF, "renamed", integer);
    b.param(derivedF, {}, string, ParameterDirection::Return); // the result does not count
    CHECK(accessibleOperations(b.project, {}, derived) == Ids{derivedF});

    SUBCASE("overloads are different operations") {
        const ElementId overload = b.op(base, "f");
        b.param(overload, "x", string);
        CHECK(accessibleOperations(b.project, {}, derived) == Ids{derivedF, overload});
    }
    SUBCASE("a realised interface operation") {
        b.realize(base, contract);
        const ElementId declared = b.op(contract, "f");
        b.param(declared, "x", integer);
        const ElementId only = b.op(contract, "only");
        CHECK(accessibleOperations(b.project, {}, derived) == Ids{derivedF, only});
        CHECK(accessibleOperations(b.project, {}, contract) == Ids{declared, only});
    }
    SUBCASE("a private override hides the public original") {
        b.change([&](Transaction& tx) { return tx.edit(derivedF).visibility = V::Private; });
        CHECK(accessibleOperations(b.project, {}, derived).empty());
        CHECK(accessibleOperations(b.project, derived, derived) == Ids{derivedF});
    }
    SUBCASE("a shortcut to the grandparent does not win over the parent") {
        const ElementId low = b.cls("Low");
        b.extend(low, base);
        b.extend(low, derived);
        CHECK(accessibleOperations(b.project, {}, low) == Ids{derivedF});
    }
    SUBCASE("unrelated parents with the same operation") {
        const ElementId low = b.cls("Low"), other = b.interfaceType("Other");
        b.extend(low, base);
        b.realize(low, other);
        const ElementId same = b.op(other, "f");
        b.param(same, "x", integer);
        CHECK(accessibleOperations(b.project, {}, low) == Ids{baseF});
        b.change([&](Transaction& tx) { return tx.edit(baseF).visibility = V::Private; });
        CHECK(accessibleOperations(b.project, {}, low) == Ids{same});
    }
}

TEST_CASE("the sample: only public operations of Order for a customer") {
    const Project p = makeSampleProject();
    const ElementId order = findByName(p, K::Class, "Order"), customer = findByName(p, K::Class, "Customer");
    CHECK(accessibleOperations(p, customer, order) ==
          Ids{findByName(p, K::Operation, "addItem"), findByName(p, K::Operation, "pay")});
    CHECK(accessibleOperations(p, order, order).size() == 3);
    CHECK(lifelineClass(p, findByName(p, K::Lifeline, "cart")) == order);
    CHECK_FALSE(lifelineClass(p, order));
    CHECK_FALSE(lifelineClass(p, kDangling));
}

TEST_CASE("usages") {
    const Project p = makeSampleProject();
    const Usages order = findUsages(p, findByName(p, K::Class, "Order"));
    const auto uses = [&](K kind) {
        return std::ranges::any_of(order.elements, [&](ElementId id) { return p.get(id).kind == kind; });
    };
    CHECK(uses(K::Property));
    CHECK(uses(K::UseCase));
    CHECK(uses(K::StateMachine));
    CHECK(uses(K::Interaction));
    CHECK(order.diagrams.size() == 1);

    const Usages pay = findUsages(p, findByName(p, K::Operation, "pay"));
    CHECK(pay.elements.size() == 2); // the transition trigger and the call action
    CHECK(pay.diagrams.empty());
    CHECK(findUsages(p, findByName(p, K::Interaction, "Add item")).diagrams.size() == 1); // context
    CHECK(findUsages(p, {}).elements.empty());
    CHECK(findUsages(p, kDangling).elements.empty());
}

TEST_CASE("multiplicity text (7.5.4)") {
    CHECK(toUmlText(Multiplicity{}) == "1");
    CHECK(toUmlText(Multiplicity{0, 1}) == "0..1");
    CHECK(toUmlText(Multiplicity{0, std::nullopt}) == "*");
    CHECK(toUmlText(Multiplicity{1, std::nullopt}) == "1..*");
    CHECK(toUmlText(Multiplicity{3, 3}) == "3");
    CHECK(toUmlText(Multiplicity{5, 2}) == "5..2"); // wrong, but shown as it is
    CHECK(toUmlText(Multiplicity{0, 0}) == "0");
}

TEST_CASE("property text (9.5.4)") {
    Builder b;
    const ElementId integer = b.primitive("Integer"), cls = b.cls("C");
    PropertyData data;
    const auto text = [&](std::string name, V visibility = V::Public) {
        const ElementId id = b.add(K::Property, cls, std::move(name), data);
        b.change([&](Transaction& tx) { return tx.edit(id).visibility = visibility; });
        return toUmlText(b.project, id);
    };
    CHECK(text("size") == "+ size");
    data.type = integer;
    CHECK(text("size", V::Private) == "- size : Integer");
    CHECK(text("size", V::Protected) == "# size : Integer");
    CHECK(text("size", V::Package) == "~ size : Integer");
    CHECK(text("") == "+ : Integer");
    data.multiplicity = Multiplicity{0, 1};
    data.defaultValue = "5";
    data.isDerived = data.isReadOnly = data.isOrdered = true;
    data.isUnique = false;
    CHECK(text("size") == "+ /size : Integer[0..1] = 5 {readOnly, ordered, nonunique}");
    data = {};
    data.type = kDangling;
    CHECK(text("lost") == "+ lost");
}

TEST_CASE("operation text (9.6.4)") {
    Builder b;
    const ElementId integer = b.primitive("Integer"), string = b.primitive("String");
    const ElementId op = b.op(b.cls("C"), "getName");
    CHECK(toUmlText(b.project, op) == "+ getName()");
    const ElementId id = b.param(op, "id", integer);
    const ElementId result = b.param(op, "result", string, ParameterDirection::Return);
    CHECK(toUmlText(b.project, op) == "+ getName(id : Integer) : String"); // the example of PLAN.md 4.3
    const ElementId out = b.param(op, "rest", string, ParameterDirection::Out);
    b.param(op, "both", {}, ParameterDirection::InOut);
    b.change([&](Transaction& tx) {
        tx.edit(id).as<ParameterData>().defaultValue = "0";
        tx.edit(result).as<ParameterData>().multiplicity = Multiplicity{0, std::nullopt};
        return tx.edit(op).as<OperationData>().isQuery = true;
    });
    CHECK(toUmlText(b.project, op) == "+ getName(id : Integer = 0, out rest : String, inout both) : String[*] {query}");
    CHECK(toUmlText(b.project, out) == "out rest : String");
}

TEST_CASE("transition text (14.2.4)") {
    Builder b;
    const ElementId op = b.op(b.cls("C"), "pay"), signal = b.add(K::Signal, b.root(), "Cancel");
    TransitionData data;
    const auto text = [&] { return toUmlText(b.project, b.add(K::Transition, b.root(), {}, data)); };
    CHECK(text().empty());
    data.guard = "total > 0";
    CHECK(text() == "[total > 0]");
    data.triggers = {{TriggerKind::Call, op, {}}, {TriggerKind::Signal, signal, {}}};
    data.effect = "notify()";
    CHECK(text() == "pay, Cancel [total > 0] / notify()");
    data = {};
    data.triggers = {{TriggerKind::Change, {}, "x > 1"}, {TriggerKind::Change, {}, "when y"},
                     {TriggerKind::Time, {}, "5 s"},     {TriggerKind::Time, {}, "at noon"},
                     {TriggerKind::Any, {}, {}},         {TriggerKind::Call, kDangling, {}}};
    CHECK(text() == "when x > 1, when y, after 5 s, at noon, all");
}

TEST_CASE("text of other elements") {
    const Project p = makeSampleProject();
    CHECK(toUmlText(p, findByName(p, K::Lifeline, "cart")) == "cart : Order");
    CHECK(toUmlText(p, findByName(p, K::Message, "addItem")) == "addItem(1)");
    CHECK(toUmlText(p, findByName(p, K::Class, "Order")) == "Order");
    CHECK(toUmlText(p, kDangling).empty());

    Builder b;
    const ElementId message = b.add(K::Message, b.root(), "old name");
    CHECK(toUmlText(b.project, message) == "old name()");
    const ElementId op = b.op(b.cls("C"), "renamed");
    b.change([&](Transaction& tx) { return tx.edit(message).as<MessageData>().signature = op; });
    CHECK(toUmlText(b.project, message) == "renamed()"); // follows the operation
    b.change([&](Transaction& tx) { return tx.edit(message).as<MessageData>().sort = MessageSort::Reply; });
    CHECK(toUmlText(b.project, message) == "renamed");
    CHECK(toUmlText(b.project, b.add(K::ControlFlow, b.root(), {}, ActivityEdgeData{{}, {}, "ok", "2"})) ==
          "[ok] {weight=2}");
}

TEST_CASE("qualified names leave out the root") {
    Builder b;
    const ElementId package = b.add(K::Package, b.root(), "shop");
    const ElementId cls = b.add(K::Class, package, "Order");
    CHECK(qualifiedName(b.project, cls) == "shop::Order");
    CHECK(qualifiedName(b.project, package) == "shop");
    CHECK(qualifiedName(b.project, b.root()).empty());
    CHECK(qualifiedName(b.project, kDangling).empty());
}
