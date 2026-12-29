#include "editor.h"

#include "core/sample.h"
#include "diagrams/common/registry.h"

#include <cmath>
#include <set>

using namespace kuml;
using kuml::test::UseCaseEditor;

namespace {

using K = ElementKind;
using Ids = std::vector<ElementId>;

} // namespace

TEST_CASE("the use case diagram is registered and its texts are translated") {
    UseCaseEditor e;
    const DiagramTypeRegistry registry = createDiagramTypes();
    REQUIRE(registry.find(DiagramKind::UseCase));
    std::set<std::string> ids;
    for (const Tool& tool : registry.find(DiagramKind::UseCase)->tools()) {
        CHECK(ids.insert(tool.id).second);
        for (const std::string& language : translator().languages())
            CHECK(translator().texts(language).contains(tool.labelKey));
    }
    CHECK(ids.size() == 7);
}

// --- Appearance --------------------------------------------------------------

TEST_CASE("how actors, use cases and boundaries look") {
    UseCaseEditor e;
    const ViewId actor = e.create("usecase.actor", {0, 0});
    const ViewId useCase = e.create("usecase.usecase", {200, 0});
    const ViewId boundary = e.create("usecase.subject", {500, 0});
    const auto describe = [&](ViewId id) { return e.type.describe(e.project, e.node(id)); };
    CHECK(describe(actor).shape == NodeShape::Actor);
    CHECK(describe(useCase).shape == NodeShape::Ellipse);
    CHECK(describe(useCase).compartments.size() == 1);
    CHECK(describe(boundary).shape == NodeShape::Rectangle);
    CHECK(describe(boundary).isContainer);
    CHECK_FALSE(describe(boundary).compartments[0][0].centered); // top left corner
    CHECK(e.elementOf(boundary).kind == K::Class);
    CHECK(e.elementOf(boundary).name == "System");
    CHECK(e.elementOf(e.create("usecase.usecase", {200, 100})).name == "Use case2");

    const ElementId point = e.point(e.node(useCase).element, "selection");
    REQUIRE(describe(useCase).compartments.size() == 2);
    CHECK(describe(useCase).compartments[1][0].text == "extension points");
    CHECK(describe(useCase).compartments[1][1].text == "selection");

    // The line between the compartments ends at the ellipse.
    e.change([&](Transaction& tx) {
        tx.edit(point).name = "a very long name of an extension point";
        return fitNodes(tx, e.diagram, e.type, e.measurer, {});
    });
    const auto painter = e.draw(useCase);
    REQUIRE(painter.lines.size() == 1);
    const Rect r = e.node(useCase).bounds;
    for (const Vec2 end : painter.lines[0]) {
        const float x = (end.x - r.center().x) / (r.size.x / 2);
        const float y = (end.y - r.center().y) / (r.size.y / 2);
        CHECK(std::abs(x * x + y * y - 1.0f) < 0.01f);
    }
    const ViewId contract = e.show(e.interfaceType("Service"));
    CHECK(describe(contract).compartments[0][0].text == "«interface»");
}

TEST_CASE("after fitting, all text of a use case diagram lies inside its node") {
    UseCaseEditor e;
    const ViewId boundary = e.create("usecase.subject", {300, 0});
    const ViewId inside = e.create("usecase.usecase", {330, 60});
    const ViewId plain = e.create("usecase.usecase", {330, 160});
    const ViewId actor = e.create("usecase.actor", {0, 0});
    const ElementId note = e.add(K::Comment, e.root(), {}, CommentData{"első sor\n\nmásodik, hosszabb sor", {}});
    e.drop(note, {0, 900});
    e.change([&](Transaction& tx) {
        for (const ViewId id : {boundary, inside, plain, actor}) {
            tx.edit(e.node(id).element).name = "Árvíztűrő tükörfúrógép használata éjszaka " + std::to_string(id.value);
            tx.edit(e.node(id).element).stereotype = "igen hosszú sztereotípia";
        }
        for (int i = 1; i < 8; ++i)
            tx.create(K::ExtensionPoint, e.node(inside).element, std::string(std::size_t(i) * 9, 'x'));
        return fitNodes(tx, e.diagram, e.type, e.measurer, {});
    });
    std::size_t lines = 0;
    for (const auto& [id, node] : e.views().nodes) {
        const Vec2 radius = node.bounds.size * 0.5f;
        const bool ellipse = e.type.describe(e.project, node).shape == NodeShape::Ellipse;
        for (const auto& text : e.draw(id).texts) {
            CAPTURE(text.text);
            ++lines;
            const Vec2 low = text.bounds.min(), high = text.bounds.max();
            CHECK(test::encloses(node.bounds, text.bounds));
            if (ellipse)
                for (const Vec2 corner : {low, high, Vec2{low.x, high.y}, Vec2{high.x, low.y}}) {
                    const Vec2 d = corner - node.bounds.center();
                    CHECK((d.x * d.x) / (radius.x * radius.x) + (d.y * d.y) / (radius.y * radius.y) <= 1.0f);
                }
        }
        if (node.parent)
            CHECK(test::encloses(e.node(node.parent).bounds, node.bounds));
    }
    CHECK(lines == 19);
}

TEST_CASE("how the lines of a use case diagram look") {
    UseCaseEditor e;
    const ViewId a = e.show(e.useCase("A"));
    const ViewId c = e.show(e.useCase("C"));
    const ViewId actor = e.show(e.actor("User"));
    const auto look = [&](ViewId id) { return e.type.edgeAppearance(e.project, e.edge(id)); };

    const ViewId include = e.connect("usecase.include", a, c);
    CHECK(look(include).dashed);
    CHECK(look(include).target == EdgeEnd::OpenArrow);
    CHECK(look(include).source == EdgeEnd::None);
    translator().setLanguage("hu"); // keywords are notation
    CHECK(e.label(include, LabelRole::Stereotype) == "«include»");

    const ViewId extend = e.connect("usecase.extend", c, a);
    CHECK(look(extend).dashed);
    CHECK(look(extend).target == EdgeEnd::OpenArrow);
    CHECK(e.type.edgeLabels(e.project, e.edge(extend)).size() == 1);
    const ElementId first = e.point(e.node(a).element, "selection");
    const ElementId second = e.point(e.node(a).element, "payment");
    e.change([&](Transaction& tx) {
        auto& data = tx.edit(e.edge(extend).element).as<ExtendData>();
        data.condition = "customer selected HELP";
        data.extensionPoints = {first};
        return true;
    });
    CHECK(e.label(extend, LabelRole::Stereotype) == "«extend»");
    CHECK(e.label(extend, LabelRole::Guard) == "condition: {customer selected HELP}");
    CHECK(e.label(extend, LabelRole::Weight) == "  extension point: selection  ");
    e.change([&](Transaction& tx) {
        tx.edit(e.edge(extend).element).as<ExtendData>().extensionPoints = {first, second};
        return true;
    });
    CHECK(e.label(extend, LabelRole::Weight) == "  extension points: selection, payment  ");

    const ViewId general = e.connect("usecase.generalization", a, c);
    CHECK(look(general).target == EdgeEnd::HollowTriangle);

    const ViewId line = e.connect("usecase.association", actor, a);
    e.change([&](Transaction& tx) {
        const auto ends = tx.project().get(e.edge(line).element).as<AssociationData>().memberEnds;
        tx.edit(ends[0]).as<PropertyData>().multiplicity = Multiplicity{1, 1};
        tx.edit(ends[1]).as<PropertyData>().multiplicity = Multiplicity{0, 1};
        return true;
    });
    CHECK(e.label(line, LabelRole::SourceMultiplicity) == "1");
    CHECK(e.label(line, LabelRole::TargetMultiplicity) == "0..1");
}

// --- Subjects ----------------------------------------------------------------

TEST_CASE("a use case drawn in a boundary gets its subject") {
    UseCaseEditor e;
    const ViewId boundary = e.create("usecase.subject", {300, 0});
    const ElementId system = e.node(boundary).element;
    const ViewId useCase = e.create("usecase.usecase", {340, 60});
    CHECK(e.node(useCase).parent == boundary);
    CHECK(e.subjects(useCase) == Ids{system});
    CHECK(e.elementOf(useCase).owner == e.root()); // the subject need not own it
    CHECK(test::encloses(e.node(boundary).bounds, e.node(useCase).bounds));

    // An actor is never inside.
    const ViewId actor = e.create("usecase.actor", {340, 160});
    CHECK_FALSE(e.node(actor).parent);
    CHECK_FALSE(e.node(actor).bounds.intersects(e.node(boundary).bounds));
    const ViewId right = e.create("usecase.actor", {600, 160});
    CHECK(e.node(right).bounds.min().x > e.node(boundary).bounds.max().x);
}

TEST_CASE("a boundary drawn around use cases takes them in") {
    UseCaseEditor e;
    const ViewId inside = e.create("usecase.usecase", {50, 60});
    const ViewId outside = e.create("usecase.usecase", {900, 60});
    const ViewId boundary = e.create("usecase.subject", {0, 0});
    CHECK(e.node(inside).parent == boundary);
    CHECK(e.subjects(inside) == Ids{e.node(boundary).element});
    CHECK_FALSE(e.node(outside).parent);
    CHECK(e.subjects(outside).empty());
}

TEST_CASE("moving a use case in and out of boundaries") {
    UseCaseEditor e;
    const ViewId first = e.create("usecase.subject", {0, 0});
    const ViewId second = e.create("usecase.subject", {600, 0});
    const ViewId useCase = e.create("usecase.usecase", {400, 400});
    const ElementId a = e.node(first).element, c = e.node(second).element;
    const Project before = e.project;

    CHECK(e.dragTo(useCase, {40, 60}));
    CHECK(e.subjects(useCase) == Ids{a});
    e.stack.undo(e.project);
    CHECK(e.project == before);
    e.stack.redo(e.project);
    CHECK(e.dragTo(useCase, {640, 60}));
    CHECK(e.subjects(useCase) == Ids{c});
    CHECK(e.node(useCase).parent == second);
    CHECK_FALSE(e.dragTo(useCase, {660, 80})); // still the same one
    CHECK(e.dragTo(useCase, {400, 400}));
    CHECK(e.subjects(useCase).empty());
    CHECK_FALSE(e.node(useCase).parent);

    // Actors are put beside it, boundaries stay on their own.
    const ViewId actor = e.create("usecase.actor", {400, 600});
    CHECK(e.dragTo(actor, {30, 60}));
    CHECK_FALSE(e.node(actor).parent);
    CHECK_FALSE(e.node(actor).bounds.intersects(e.node(first).bounds));
    CHECK_FALSE(e.change([&](Transaction& tx) { return e.type.reparent(tx, e.diagram, second, first); }));
    CHECK_FALSE(e.change([&](Transaction& tx) { return e.type.reparent(tx, e.diagram, useCase, actor); }));
    CHECK_FALSE(e.change([&](Transaction& tx) { return e.type.reparent(tx, e.diagram, ViewId{9999}, first); }));
}

TEST_CASE("a use case leaves the boundary when its subject is removed elsewhere") {
    UseCaseEditor e;
    const ViewId boundary = e.create("usecase.subject", {0, 0});
    const ViewId useCase = e.create("usecase.usecase", {40, 60});
    const auto take = [&] {
        e.edit([&](Transaction& tx) {
            tx.edit(e.node(useCase).element).as<UseCaseData>().subjects.clear();
            return true;
        });
    };
    SUBCASE("in the properties") {
        take();
        CHECK_FALSE(e.node(useCase).parent);
        CHECK_FALSE(e.node(useCase).bounds.intersects(e.node(boundary).bounds));
    }
    SUBCASE("on another diagram") {
        const DiagramId first = e.diagram;
        const ElementId system = e.node(boundary).element, element = e.node(useCase).element;
        e.diagram = e.newDiagram();
        e.drop(system, {0, 0});
        const ViewId other = e.drop(element, {40, 60});
        CHECK(e.node(other).parent);
        CHECK(e.dragTo(other, {600, 600}));
        e.diagram = first;
        CHECK_FALSE(e.node(useCase).parent);
    }
    SUBCASE("by deleting the class") {
        e.edit([&](Transaction& tx) {
            eraseElement(tx, e.node(boundary).element);
            return true;
        });
        CHECK_FALSE(e.node(useCase).parent);
        CHECK(e.subjects(useCase).empty());
    }
    const Project tidy = e.project;
    e.edit([](Transaction&) { return true; }, false);
    CHECK(e.project == tidy);
}

// --- Lines -------------------------------------------------------------------

TEST_CASE("impossible lines of a use case diagram are refused") {
    UseCaseEditor e;
    const ViewId user = e.show(e.actor("User"));
    const ViewId admin = e.show(e.actor("Admin"));
    const ViewId guest = e.show(e.actor("Guest"));
    const ViewId a = e.show(e.useCase("A"));
    const ViewId c = e.show(e.useCase("C"));
    const ViewId d = e.show(e.useCase("D"));
    const ViewId system = e.show(e.cls("System"));

    CHECK(e.can("usecase.association", user, a));
    CHECK(e.can("usecase.association", a, user));
    CHECK_FALSE(e.can("usecase.association", user, admin));
    CHECK_FALSE(e.can("usecase.association", user, user));
    CHECK_FALSE(e.can("usecase.association", a, c));
    CHECK_FALSE(e.can("usecase.association", user, system));

    for (const char* tool : {"usecase.include", "usecase.extend"}) {
        CAPTURE(tool);
        CHECK(e.can(tool, a, c));
        CHECK_FALSE(e.can(tool, a, a));
        CHECK_FALSE(e.can(tool, user, a));
        CHECK_FALSE(e.can(tool, a, user));
        CHECK_FALSE(e.can(tool, a, system));
    }
    e.connect("usecase.include", a, c);
    CHECK_FALSE(e.can("usecase.include", a, c)); // already there
    CHECK_FALSE(e.can("usecase.include", c, a));
    e.connect("usecase.include", c, d);
    CHECK_FALSE(e.can("usecase.include", d, a)); // a longer cycle

    const char* general = "usecase.generalization";
    CHECK_FALSE(e.can(general, user, a));
    CHECK_FALSE(e.can(general, a, user));
    CHECK_FALSE(e.can(general, a, a));
    CHECK_FALSE(e.can(general, system, a));
    CHECK_FALSE(e.can(general, system, system));
    e.connect(general, admin, user);
    CHECK(e.can(general, admin, guest)); // CLS-01 is about classes only
    CHECK_FALSE(e.can(general, user, admin));
    e.connect(general, user, guest);
    CHECK_FALSE(e.can(general, guest, admin));
    const ViewId leaf = e.show(e.add(K::Actor, e.root(), "Leaf", ClassifierData{false, true}));
    CHECK_FALSE(e.can(general, guest, leaf));

    CHECK_FALSE(e.can("usecase.unknown", a, c));
    CHECK_FALSE(e.can("usecase.include", a, {}));
    CHECK_FALSE(e.can("usecase.include", a, ViewId{98765}));
}

TEST_CASE("lines are stored with the right direction and owner") {
    UseCaseEditor e;
    const ViewId user = e.show(e.actor("User"));
    const ElementId base = e.useCase("Base"), extra = e.useCase("Extra");
    const ViewId to = e.show(base), from = e.show(extra);
    const ElementId point = e.point(base, "selection");

    const Project before = e.project;
    const ViewId extend = e.connect("usecase.extend", from, to);
    CHECK(e.extendOf(extend).source == extra);
    CHECK(e.extendOf(extend).target == base);
    CHECK(e.extendOf(extend).extensionPoints == Ids{point}); // the only one
    CHECK(e.elementOf(extend).owner == extra);
    e.stack.undo(e.project);
    CHECK(e.project == before);

    e.point(base, "second");
    CHECK(e.extendOf(e.connect("usecase.extend", from, to)).extensionPoints.empty()); // the user has to choose
    const ViewId include = e.connect("usecase.include", to, from);
    CHECK(e.elementOf(include).as<RelationshipData>() == RelationshipData{base, extra});
    CHECK(e.elementOf(include).owner == base);
    CHECK(e.elementOf(e.connect("usecase.association", user, to)).owner == e.root());
}

TEST_CASE("drawing a hidden relationship shows it") {
    UseCaseEditor e;
    const ElementId user = e.actor("User"), a = e.useCase("A"), c = e.useCase("C");
    const ElementId line = e.change([&](Transaction& tx) { return createAssociation(tx, e.root(), user, a); });
    const ElementId include = e.add(K::Include, a, {}, RelationshipData{a, c});
    const ViewId userView = e.show(user), aView = e.show(a), cView = e.show(c);
    const ViewId drawn = e.connect("usecase.association", aView, userView); // the other way round
    CHECK(e.edge(drawn).element == line);
    CHECK(e.edge(drawn).source == userView);
    CHECK(e.edge(e.connect("usecase.include", aView, cView)).element == include);
}

TEST_CASE("moving line ends on a use case diagram") {
    UseCaseEditor e;
    const ViewId user = e.show(e.actor("User")), admin = e.show(e.actor("Admin"));
    const ViewId a = e.show(e.useCase("A")), c = e.show(e.useCase("C")), d = e.show(e.useCase("D"));
    e.point(e.node(a).element, "old");
    const ElementId point = e.point(e.node(d).element, "new");

    const ViewId extend = e.connect("usecase.extend", c, a);
    CHECK_FALSE(e.canMove(extend, EdgeSide::Target, c));
    CHECK_FALSE(e.canMove(extend, EdgeSide::Target, user));
    REQUIRE(e.canMove(extend, EdgeSide::Target, d));
    CHECK(e.move(extend, EdgeSide::Target, d));
    CHECK(e.extendOf(extend).extensionPoints == Ids{point}); // of the new use case

    const ViewId line = e.connect("usecase.association", user, a);
    CHECK(e.canMove(line, EdgeSide::Source, admin));
    CHECK_FALSE(e.canMove(line, EdgeSide::Source, c));

    const ViewId first = e.connect("usecase.include", a, c);
    e.connect("usecase.include", c, d);
    const ViewId third = e.connect("usecase.include", a, d);
    CHECK_FALSE(e.canMove(third, EdgeSide::Target, c)); // twice the same
    CHECK_FALSE(e.canMove(first, EdgeSide::Source, d)); // a cycle

    // The other diagram follows.
    const DiagramId main = e.diagram;
    const ElementId element = e.edge(line).element, adminId = e.node(admin).element, aId = e.node(a).element;
    e.diagram = e.newDiagram();
    for (const ElementId id : {e.project.get(main).nodes.at(user).element, adminId, aId})
        e.drop(id);
    const ViewId copy = e.views().edges.begin()->first;
    CHECK(e.edge(copy).element == element);
    const DiagramId second = e.diagram;
    e.diagram = main;
    CHECK(e.move(line, EdgeSide::Source, admin));
    e.diagram = second;
    CHECK(e.node(e.edge(copy).source).element == adminId);
}

// --- Dropping ----------------------------------------------------------------

TEST_CASE("dropped elements bring their lines") {
    UseCaseEditor e;
    const ElementId user = e.actor("User"), a = e.useCase("A"), c = e.useCase("C");
    e.change([&](Transaction& tx) { return createAssociation(tx, e.root(), user, a); });
    e.add(K::Include, a, {}, RelationshipData{a, c});
    e.add(K::Extend, c, {}, ExtendData{c, a, {}, {}});
    const ElementId general = e.extend(c, a);
    const ElementId note = e.add(K::Comment, e.root(), {}, CommentData{"!", {a}});
    const ViewId userView = e.drop(user, {0, 0});
    e.drop(c, {500, 0});
    const ViewId noteView = e.drop(note, {0, 300});
    CHECK(e.type.describe(e.project, e.node(noteView)).shape == NodeShape::Note);
    CHECK(e.views().edges.empty());
    CHECK_FALSE(e.drop(general));

    const Project before = e.project;
    const ViewId view = e.drop(a, {200, 0});
    CHECK(e.views().edges.size() == 5);
    CHECK(e.drop(a) == view);
    CHECK(e.drop(user) == userView);
    CHECK(e.drop(general));
    e.stack.undo(e.project);
    CHECK(e.project == before);
}

TEST_CASE("a class becomes the boundary of its use cases") {
    UseCaseEditor e;
    const ElementId system = e.cls("Shop");
    const ElementId own = e.add(K::UseCase, e.root(), "Buy", UseCaseData{{system}});
    const ElementId foreign = e.useCase("Sleep");
    const ViewId ownView = e.drop(own, {50, 80});
    const ViewId foreignView = e.drop(foreign, {50, 160});
    const ViewId boundary = e.drop(system, {0, 0});
    CHECK(e.node(ownView).parent == boundary);
    CHECK_FALSE(e.node(foreignView).parent); // showing a class does not change the model
    CHECK(e.project.get(foreign).as<UseCaseData>().subjects.empty());

    // Dropping a use case into a boundary draws it inside.
    const ElementId third = e.useCase("Pay");
    const ViewId thirdView = e.drop(third, {100, 100});
    CHECK(e.subjects(thirdView) == Ids{system});

    // 18.1.4: once in every subject.
    const ViewId other = e.create("usecase.subject", {900, 0});
    const ViewId again = e.drop(own, {940, 80});
    CHECK(again != ownView);
    CHECK(e.node(again).parent == other);
    CHECK(e.node(ownView).parent == boundary);
    CHECK(e.subjects(ownView).size() == 2);
}

TEST_CASE("what cannot be dropped on a use case diagram") {
    UseCaseEditor e;
    const ElementId a = e.useCase("A");
    CHECK_FALSE(e.drop(e.root()));
    CHECK_FALSE(e.drop(e.point(a, "p")));
    CHECK_FALSE(e.drop(e.add(K::StateMachine, e.root(), "M")));
    CHECK_FALSE(e.drop(ElementId{98765}));
    CHECK(e.views().nodes.empty());
}

// --- Menu --------------------------------------------------------------------

TEST_CASE("extension points from the menu") {
    UseCaseEditor e;
    const ViewId base = e.show(e.useCase("Base")), extra = e.show(e.useCase("Extra"));
    const ViewId extend = e.connect("usecase.extend", extra, base);
    CHECK(e.choose(base, "new_extension_point"));
    CHECK(e.choose(base, "new_extension_point"));
    const Ids points = e.elementOf(base).children;
    REQUIRE(points.size() == 2);
    CHECK(e.project.get(points[1]).name == "extension point2");

    const std::string second = "Extension point: extension point2";
    CHECK_FALSE(e.menu(extend, second).checked);
    CHECK(e.choose(extend, second));
    CHECK(e.extendOf(extend).extensionPoints == Ids{points[1]});
    CHECK(e.menu(extend, second).checked);
    CHECK(e.choose(extend, second)); // again: no longer
    CHECK(e.extendOf(extend).extensionPoints.empty());
    CHECK(e.choose(extend, "new_point_here"));
    CHECK(e.extendOf(extend).extensionPoints == Ids{e.elementOf(base).children.back()});
}

TEST_CASE("reversing a line") {
    UseCaseEditor e;
    const ElementId a = e.useCase("A"), c = e.useCase("C"), d = e.useCase("D");
    const ViewId aView = e.show(a), cView = e.show(c), dView = e.show(d);
    const ViewId extend = e.connect("usecase.extend", aView, cView);
    const Project before = e.project;
    CHECK(e.choose(extend, "swap_ends"));
    CHECK(e.extendOf(extend).source == c);
    CHECK(e.elementOf(extend).owner == c);
    CHECK(e.edge(extend).source == cView);
    CHECK(e.edge(extend).target == aView);
    CHECK(e.choose(extend, "swap_ends"));
    e.stack.undo(e.project);
    e.stack.undo(e.project);
    CHECK(e.project == before);

    const ViewId include = e.connect("usecase.include", aView, cView);
    CHECK(e.menu(include, "swap_ends").enabled);
    e.connect("usecase.include", aView, dView);
    e.connect("usecase.include", dView, cView);
    CHECK_FALSE(e.menu(include, "swap_ends").enabled); // would close a cycle
}

TEST_CASE("new related use cases") {
    UseCaseEditor e;
    const ViewId boundary = e.create("usecase.subject", {300, 0});
    const ViewId base = e.create("usecase.usecase", {340, 60});
    const ViewId actor = e.create("usecase.actor", {0, 0});
    CHECK(e.choose(base, "new_included"));
    CHECK(e.choose(base, "new_extending"));
    CHECK(e.choose(actor, "new_usecase"));
    CHECK(e.views().nodes.size() == 6);
    CHECK(e.views().edges.size() == 3);
    for (const auto& [id, node] : e.views().nodes) {
        if (e.elementOf(id).kind == K::UseCase) {
            CHECK(node.parent == boundary);
            CHECK(e.subjects(id) == Ids{e.node(boundary).element});
        }
        for (const auto& [other, view] : e.views().nodes)
            if (id != other && id != boundary && other != boundary)
                CHECK_FALSE(node.bounds.intersects(view.bounds));
    }
    for (const auto& [id, edge] : e.views().edges)
        if (e.elementOf(id).kind == K::Extend)
            CHECK(edge.target == base);
}

TEST_CASE("showing what is missing") {
    UseCaseEditor e;
    const ElementId system = e.cls("Shop");
    const ElementId a = e.add(K::UseCase, e.root(), "A", UseCaseData{{system}});
    const ElementId c = e.add(K::UseCase, e.root(), "C", UseCaseData{{system}});
    const ViewId boundary = e.drop(system, {0, 0});
    const ViewId alone = e.drop(a, {800, 0});
    CHECK(e.choose(boundary, "show_usecases"));
    CHECK(e.node(alone).parent == boundary);
    CHECK(e.views().nodes.size() == 3);
    CHECK_FALSE(e.menu(boundary, "show_usecases").enabled);

    CHECK_FALSE(e.menu(alone, "show_lines").enabled);
    e.add(K::Include, a, {}, RelationshipData{a, c});
    CHECK(e.choose(alone, "show_lines"));
    CHECK(e.views().edges.size() == 1);
}

TEST_CASE("the menu entries of a use case diagram are translated") {
    UseCaseEditor e;
    const ViewId boundary = e.create("usecase.subject", {300, 0});
    const ViewId a = e.create("usecase.usecase", {340, 60}), c = e.create("usecase.usecase", {340, 160});
    const ViewId actor = e.create("usecase.actor", {0, 0});
    const ViewId extend = e.connect("usecase.extend", a, c);
    std::size_t count = 0;
    for (const ViewId id : {boundary, a, actor, extend})
        for (const MenuAction& action : e.type.menuActions(e.project, e.views(), id))
            for (const std::string& language : translator().languages()) {
                CAPTURE(action.labelKey);
                CHECK(translator().texts(language).contains(action.labelKey));
                ++count;
            }
    CHECK(count == 10 * 3);
}
