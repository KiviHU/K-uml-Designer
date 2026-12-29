#include "../../core/builder.h"
#include "../recording_painter.h"
#include "canvas/node_bounds.h"
#include "canvas/scene.h"
#include "core/command/model_edits.h"
#include "core/sample.h"
#include "diagrams/class/class_diagram.h"
#include "diagrams/common/registry.h"
#include "i18n/translator.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <set>
#include <tuple>

using namespace kuml;

namespace {

using K = ElementKind;

// A class diagram of the root package with shortcuts for what the user does.
struct Bench : test::Builder {
    ClassDiagramType type;
    DiagramId diagram;

    Bench() {
        translator().load(std::filesystem::path(KUML_ASSETS_DIR) / "lang");
        translator().setLanguage("en");
        diagram = change([&](Transaction& tx) { return tx.createDiagram(DiagramKind::Class, root(), "Main").id; });
    }

    const Diagram& views() const { return project.get(diagram); }
    const NodeView& node(ViewId id) const { return views().nodes.at(id); }
    const EdgeView& edge(ViewId id) const { return views().edges.at(id); }
    const Element& elementOf(ViewId id) const {
        const auto it = views().nodes.find(id);
        return project.get(it != views().nodes.end() ? it->second.element : edge(id).element);
    }

    ViewId create(const std::string& tool, Vec2 at = {}, ViewId parent = {}) {
        return change([&](Transaction& tx) { return type.createNode(tx, diagram, tool, at, parent); });
    }
    ViewId show(ElementId element) {
        return change([&](Transaction& tx) { return tx.addNode(diagram, element, {{0, 0}, {120, 60}}).id; });
    }
    ViewId drop(ElementId element, Vec2 at = {}) {
        return change([&](Transaction& tx) { return type.dropElement(tx, diagram, element, at); });
    }
    bool can(const std::string& tool, ViewId source, ViewId target) const {
        return type.canConnect(project, views(), {tool, source, target, {}, {}});
    }
    ViewId connect(const std::string& tool, ViewId source, ViewId target) {
        REQUIRE(can(tool, source, target));
        const ViewId created =
            change([&](Transaction& tx) { return type.createEdge(tx, diagram, {tool, source, target, {}, {}}); });
        REQUIRE(created);
        return created;
    }
    bool reparent(ViewId view, ViewId parent) {
        return change([&](Transaction& tx) { return type.reparent(tx, diagram, view, parent); });
    }
    const MenuAction* action(const std::vector<MenuAction>& actions, const std::string& name) const {
        const auto it = std::ranges::find(actions, "diagram_class.menu." + name, &MenuAction::labelKey);
        return it == actions.end() ? nullptr : &*it;
    }
    bool runAction(ViewId view, const std::string& name) {
        const std::vector<MenuAction> actions = type.menuActions(project, views(), view);
        const MenuAction* found = action(actions, name);
        REQUIRE(found);
        REQUIRE(found->enabled);
        return change([&](Transaction& tx) { return found->apply(tx); });
    }
    const PropertyData& end(ElementId association, std::size_t index) const {
        return project.get(project.get(association).as<AssociationData>().memberEnds[index]).as<PropertyData>();
    }
    template <class F> void editEnd(ElementId association, std::size_t index, F&& f) {
        change([&](Transaction& tx) {
            f(tx.edit(tx.project().get(association).as<AssociationData>().memberEnds[index]));
            return true;
        });
    }
    std::string label(ViewId view, LabelRole role) const {
        for (const EdgeLabel& l : type.edgeLabels(project, edge(view)))
            if (l.role == role)
                return l.text;
        return {};
    }
};

std::vector<std::string> texts(const std::vector<TextLine>& lines) {
    std::vector<std::string> result;
    for (const TextLine& line : lines)
        result.push_back(line.text);
    return result;
}

} // namespace

// --- Tools -------------------------------------------------------------------

TEST_CASE("the class diagram is registered and its texts are translated") {
    Bench b;
    const DiagramTypeRegistry registry = createDiagramTypes();
    REQUIRE(registry.find(DiagramKind::Class));
    std::set<std::string> ids;
    for (const Tool& tool : registry.find(DiagramKind::Class)->tools()) {
        CAPTURE(tool.id);
        CHECK(ids.insert(tool.id).second);
        for (const std::string& language : translator().languages())
            CHECK(translator().texts(language).contains(tool.labelKey));
    }
    CHECK(ids.size() == 14);
}

TEST_CASE("new elements get a free name in the current language") {
    Bench b;
    CHECK(b.elementOf(b.create("class.class")).name == "Class");
    CHECK(b.elementOf(b.create("class.class")).name == "Class2");
    CHECK(b.elementOf(b.create("class.class")).name == "Class3");
    translator().setLanguage("hu");
    CHECK(b.elementOf(b.create("class.interface")).name == "Interfész");
    CHECK(b.elementOf(b.create("class.class")).name == "Osztály");
    const ViewId comment = b.create("class.comment");
    CHECK(b.elementOf(comment).as<CommentData>().body == "Megjegyzés");
    translator().setLanguage("en");
    CHECK_FALSE(b.create("class.unknown"));
}

TEST_CASE("every tool creates its element, and undo restores the project exactly") {
    Bench b;
    const std::pair<const char*, K> kinds[] = {
        {"class.class", K::Class}, {"class.interface", K::Interface}, {"class.enumeration", K::Enumeration},
        {"class.datatype", K::DataType}, {"class.signal", K::Signal}, {"class.package", K::Package},
        {"class.comment", K::Comment}};
    for (const auto& [tool, kind] : kinds) {
        CAPTURE(tool);
        const Project before = b.project;
        const ViewId view = b.create(tool, {30, 40});
        REQUIRE(view);
        CHECK(b.elementOf(view).kind == kind);
        CHECK(b.elementOf(view).owner == b.root());
        CHECK(b.node(view).bounds.pos == Vec2{30, 40});
        CHECK(b.node(view).bounds.size.x >= 120);
        const Project after = b.project;
        b.stack.undo(b.project);
        CHECK(b.project == before);
        b.stack.redo(b.project);
        CHECK(b.project == after);
    }

    const ViewId first = b.show(b.cls("First"));
    const ViewId second = b.show(b.cls("Second"));
    const ViewId contract = b.show(b.interfaceType("Contract"));
    const ViewId comment = b.create("class.comment");
    const std::tuple<const char*, ViewId, K> lines[] = {
        {"class.association", second, K::Association},       {"class.aggregation", second, K::Association},
        {"class.composition", second, K::Association},       {"class.generalization", second, K::Generalization},
        {"class.realization", contract, K::InterfaceRealization}, {"class.dependency", second, K::Dependency}};
    for (const auto& [tool, target, kind] : lines) {
        CAPTURE(tool);
        const Project before = b.project;
        const ViewId view = b.connect(tool, first, target);
        CHECK(b.elementOf(view).kind == kind);
        CHECK(b.edge(view).source == first);
        CHECK(b.edge(view).target == target);
        // Where the XMI writer and the UML specification expect them.
        const bool ofSource = kind == K::Generalization || kind == K::InterfaceRealization;
        CHECK(b.elementOf(view).owner == (ofSource ? b.node(first).element : b.root()));
        b.stack.undo(b.project);
        CHECK(b.project == before);
    }
    const Project before = b.project;
    b.connect("class.anchor", comment, first);
    b.stack.undo(b.project);
    CHECK(b.project == before);
}

// --- Nodes -------------------------------------------------------------------

TEST_CASE("compartments of a class") {
    Bench b;
    const ElementId order = b.cls("Order");
    const ElementId integer = b.primitive("Integer");
    b.change([&](Transaction& tx) {
        tx.edit(order).stereotype = "entity";
        tx.edit(order).as<ClassifierData>().isAbstract = true;
        Element& count = tx.create(K::Property, order, "count");
        count.visibility = Visibility::Private;
        count.as<PropertyData>().type = integer;
        count.as<PropertyData>().isStatic = true;
        Element& pay = tx.create(K::Operation, order, "pay");
        pay.as<OperationData>().isAbstract = true;
        tx.create(K::Operation, order, "all").as<OperationData>().isStatic = true;
        return true;
    });
    const ViewId view = b.show(order);
    const NodeContent content = b.type.describe(b.project, b.node(view));
    REQUIRE(content.compartments.size() == 3);
    CHECK(content.shape == NodeShape::Rectangle);
    CHECK(texts(content.compartments[0]) == std::vector<std::string>{"«entity»", "Order"});
    CHECK(content.compartments[0][0].style == FontStyle::Regular);
    CHECK(content.compartments[0][1].style == FontStyle::BoldItalic);
    CHECK(content.compartments[0][1].centered);
    CHECK(content.compartments[1] == std::vector<TextLine>{{"- count : Integer", FontStyle::Regular, true}});
    CHECK(content.compartments[2] == std::vector<TextLine>{{"+ pay()", FontStyle::Italic, false},
                                                           {"+ all()", FontStyle::Regular, true}});
}

TEST_CASE("keywords and compartments of the other kinds") {
    Bench b;
    const auto describe = [&](ElementId id) { return b.type.describe(b.project, {{}, id, {}, {}}); };
    const auto header = [&](ElementId id) { return texts(describe(id).compartments.at(0)); };
    using Lines = std::vector<std::string>;
    CHECK(header(b.cls("A")) == Lines{"A"});
    CHECK(header(b.interfaceType("B")) == Lines{"«interface»", "B"});
    CHECK(header(b.add(K::DataType, b.root(), "C")) == Lines{"«dataType»", "C"});
    CHECK(header(b.add(K::Signal, b.root(), "D")) == Lines{"«signal»", "D"});
    CHECK(header(b.primitive("String")) == Lines{"«primitive»", "String"});
    CHECK(describe(b.primitive("String")).compartments.size() == 1);

    const ElementId color = b.add(K::Enumeration, b.root(), "Color");
    b.add(K::EnumerationLiteral, color, "red");
    b.add(K::EnumerationLiteral, color, "blue");
    CHECK(header(color) == Lines{"«enumeration»", "Color"});
    REQUIRE(describe(color).compartments.size() == 2);
    CHECK(texts(describe(color).compartments[1]) == Lines{"red", "blue"});
    b.op(color, "next"); // literals stay below the operations (10.2.4)
    REQUIRE(describe(color).compartments.size() == 4);
    CHECK(texts(describe(color).compartments[2]) == Lines{"+ next()"});
    CHECK(texts(describe(color).compartments[3]) == Lines{"red", "blue"});

    const NodeContent package = describe(b.add(K::Package, b.root(), "P"));
    CHECK(package.shape == NodeShape::Folder);
    CHECK(package.isContainer);
    const NodeContent comment = describe(b.add(K::Comment, b.root(), {}, CommentData{"one\r\ntwo\n", {}}));
    CHECK(comment.shape == NodeShape::Note);
    CHECK(texts(comment.compartments[0]) == Lines{"one", "two", ""});
    CHECK(describe(ElementId{98765}).compartments.empty()); // deleted
}

TEST_CASE("association ends of a class are not listed as attributes") {
    Bench b;
    const ElementId order = b.cls("Order");
    const ElementId item = b.cls("Item");
    const ElementId line = b.change([&](Transaction& tx) {
        const ElementId id = createAssociation(tx, b.root(), order, item);
        const ElementId end = tx.project().get(id).as<AssociationData>().memberEnds[1];
        tx.edit(end).name = "items";
        tx.move(end, order);
        return id;
    });
    const ViewId view = b.show(order);
    CHECK(b.type.describe(b.project, b.node(view)).compartments[1].empty());
    // Without the association it is an ordinary attribute again.
    b.change([&](Transaction& tx) {
        tx.eraseSubtree(line);
        return true;
    });
    CHECK(texts(b.type.describe(b.project, b.node(view)).compartments[1]) == std::vector<std::string>{"+ items : Item"});
}

TEST_CASE("after fitting, all text lies inside its node") {
    Bench b;
    const ElementId type = b.add(K::DataType, b.root(), "Árvíztűrő_tükörfúrógép_azonosító");
    const ElementId wide = b.cls("Rendkívül hosszú, ékezetes nevű osztály a szegélyig");
    b.change([&](Transaction& tx) {
        tx.edit(wide).as<ClassifierData>().isAbstract = true;
        tx.create(K::Property, wide, "őű").as<PropertyData>().type = type;
        const ElementId op = tx.create(K::Operation, wide, "számol").id;
        for (const char* name : {"első", "második", "harmadik"})
            tx.create(K::Parameter, op, name).as<ParameterData>().type = type;
        return true;
    });
    const ElementId color = b.add(K::Enumeration, b.root(), "Szín");
    for (int i = 0; i < 12; ++i)
        b.add(K::EnumerationLiteral, color, std::string(5 + 4 * i, 'x'));
    const ElementId note =
        b.add(K::Comment, b.root(), {}, CommentData{"egy hosszabb megjegyzés első sora\n\nés a harmadik", {}});
    const ElementId package = b.add(K::Package, b.root(), "Nagyon hosszú nevű csomag, amelynek a neve sem lóghat ki");
    const ElementId inner = b.add(K::Class, package, "Belső osztály szintén hosszú névvel");
    b.op(inner, "művelet_amely_szélesebb_mint_a_csomag_neve_és_még_annál_is_sokkal_szélesebb");
    for (const ElementId id : {wide, type, color, note, b.interfaceType("I"), b.primitive("Boolean")})
        b.show(id);
    const ViewId outer = b.show(package);
    b.change([&](Transaction& tx) { return tx.addNode(b.diagram, inner, {{20, 60}, {10, 10}}, outer).id; });

    b.change([&](Transaction& tx) { return fitNodes(tx, b.diagram, b.type, FixedTextMeasurer(), {}); });
    std::size_t lines = 0;
    for (const auto& [id, node] : b.views().nodes) {
        CAPTURE(b.elementOf(id).name);
        test::RecordingPainter painter;
        b.type.drawNode(painter, b.project, b.views(), node);
        for (const auto& text : painter.texts) {
            CAPTURE(text.text);
            CHECK(node.bounds.contains(text.bounds.min()));
            CHECK(node.bounds.contains(text.bounds.max()));
            ++lines;
        }
        for (const auto& [otherId, other] : b.views().nodes)
            if (other.parent == id) {
                CHECK(node.bounds.contains(other.bounds.min()));
                CHECK(node.bounds.contains(other.bounds.max()));
            }
    }
    CHECK(lines > 25);
}

// --- Lines -------------------------------------------------------------------

TEST_CASE("the diamond is at the source, the whole") {
    Bench b;
    const ViewId house = b.show(b.cls("House"));
    const ViewId room = b.show(b.cls("Room"));
    const ViewId composition = b.connect("class.composition", house, room);
    const ElementId line = b.edge(composition).element;
    CHECK(b.end(line, 0).type == b.node(house).element);
    CHECK(b.end(line, 0).aggregation == Aggregation::None);
    CHECK(b.end(line, 1).type == b.node(room).element);
    CHECK(b.end(line, 1).aggregation == Aggregation::Composite); // 11.5.4: opposite the diamond
    EdgeAppearance look = b.type.edgeAppearance(b.project, b.edge(composition));
    CHECK(look.source == EdgeEnd::FilledDiamond);
    CHECK(look.target == EdgeEnd::None);
    CHECK_FALSE(look.dashed);

    look = b.type.edgeAppearance(b.project, b.edge(b.connect("class.aggregation", house, room)));
    CHECK(look.source == EdgeEnd::HollowDiamond);
}

TEST_CASE("an end can show a diamond and its navigability") {
    Bench b;
    const ViewId house = b.show(b.cls("House"));
    const ViewId room = b.show(b.cls("Room"));
    const ViewId view = b.connect("class.composition", house, room);
    const ElementId line = b.edge(view).element;
    const auto look = [&] { return b.type.edgeAppearance(b.project, b.edge(view)); };
    CHECK(look().sourceExtra == EdgeEnd::None);
    b.editEnd(line, 0, [](Element& e) { e.as<PropertyData>().navigability = Navigability::Navigable; });
    CHECK(look().source == EdgeEnd::FilledDiamond);
    CHECK(look().sourceExtra == EdgeEnd::OpenArrow);
    b.editEnd(line, 0, [](Element& e) { e.as<PropertyData>().navigability = Navigability::NotNavigable; });
    CHECK(look().source == EdgeEnd::FilledDiamond);
    CHECK(look().sourceExtra == EdgeEnd::Cross);
}

TEST_CASE("line ends show navigability") {
    Bench b;
    const ViewId a = b.show(b.cls("A"));
    const ViewId c = b.show(b.cls("C"));
    const ViewId view = b.connect("class.association", a, c);
    const ElementId line = b.edge(view).element;
    const auto look = [&] { return b.type.edgeAppearance(b.project, b.edge(view)); };
    CHECK(look().source == EdgeEnd::None);
    CHECK(look().target == EdgeEnd::None);
    b.editEnd(line, 0, [](Element& e) { e.as<PropertyData>().navigability = Navigability::NotNavigable; });
    b.editEnd(line, 1, [](Element& e) { e.as<PropertyData>().navigability = Navigability::Navigable; });
    CHECK(look().source == EdgeEnd::Cross);
    CHECK(look().target == EdgeEnd::OpenArrow);
    // An end owned by a class is always navigable.
    b.change([&](Transaction& tx) {
        tx.move(tx.project().get(line).as<AssociationData>().memberEnds[0], b.node(c).element);
        return true;
    });
    CHECK(look().source == EdgeEnd::OpenArrow);
}

TEST_CASE("appearance of the directed relationships") {
    Bench b;
    const ViewId a = b.show(b.cls("A"));
    const ViewId c = b.show(b.cls("C"));
    const ViewId i = b.show(b.interfaceType("I"));
    const auto look = [&](ViewId id) { return b.type.edgeAppearance(b.project, b.edge(id)); };
    const EdgeAppearance generalization = look(b.connect("class.generalization", a, c));
    CHECK_FALSE(generalization.dashed);
    CHECK(generalization.target == EdgeEnd::HollowTriangle);
    const EdgeAppearance realization = look(b.connect("class.realization", a, i));
    CHECK(realization.dashed);
    CHECK(realization.target == EdgeEnd::HollowTriangle);
    const ViewId use = b.connect("class.dependency", a, i);
    CHECK(look(use).dashed);
    CHECK(look(use).target == EdgeEnd::OpenArrow);
    b.change([&](Transaction& tx) {
        tx.edit(b.edge(use).element).stereotype = "use";
        return true;
    });
    CHECK(b.label(use, LabelRole::Stereotype) == "«use»");
}

TEST_CASE("labels of an association can be moved separately") {
    Bench b;
    const ViewId a = b.show(b.cls("A"));
    const ViewId c = b.show(b.cls("C"));
    const ViewId view = b.connect("class.association", a, c);
    CHECK(b.type.edgeLabels(b.project, b.edge(view)).empty());
    const ElementId line = b.edge(view).element;
    b.change([&](Transaction& tx) {
        tx.edit(line).name = "places";
        tx.edit(line).as<AssociationData>().isDerived = true;
        return true;
    });
    b.editEnd(line, 0, [](Element& e) {
        e.name = "customer";
        e.as<PropertyData>().multiplicity = Multiplicity{1, 1};
    });
    b.editEnd(line, 1, [](Element& e) {
        e.name = "orders";
        e.visibility = Visibility::Private;
        e.as<PropertyData>().multiplicity = Multiplicity{0, std::nullopt};
        e.as<PropertyData>().isOrdered = true;
    });
    CHECK(b.label(view, LabelRole::Name) == "/places");
    CHECK(b.label(view, LabelRole::SourceRole) == "+ customer");
    CHECK(b.label(view, LabelRole::SourceMultiplicity) == "1");
    CHECK(b.label(view, LabelRole::TargetRole) == "- orders {ordered}");
    CHECK(b.label(view, LabelRole::TargetMultiplicity) == "*");
    std::set<LabelRole> roles;
    for (const EdgeLabel& label : b.type.edgeLabels(b.project, b.edge(view)))
        CHECK(roles.insert(label.role).second); // one position each
    CHECK(roles.size() == 5);
}

TEST_CASE("impossible lines are refused") {
    Bench b;
    const ElementId baseClass = b.cls("Base");
    const ViewId base = b.show(baseClass);
    const ViewId derived = b.show(b.cls("Derived"));
    const ViewId other = b.show(b.cls("Other"));
    const ViewId contract = b.show(b.interfaceType("Contract"));
    const ViewId parentContract = b.show(b.interfaceType("Parent"));
    const ViewId data = b.show(b.add(K::DataType, b.root(), "Data"));
    const ViewId color = b.show(b.add(K::Enumeration, b.root(), "Color"));
    const ViewId package = b.show(b.add(K::Package, b.root(), "P"));
    const ViewId comment = b.show(b.add(K::Comment, b.root()));
    const std::string generalization = "class.generalization";
    const std::string realization = "class.realization";

    CHECK_FALSE(b.can(generalization, base, base));
    CHECK_FALSE(b.can(generalization, derived, contract));
    CHECK_FALSE(b.can(generalization, contract, derived));
    CHECK_FALSE(b.can(generalization, derived, color));
    CHECK_FALSE(b.can(generalization, data, color));
    CHECK(b.can(generalization, color, data));
    CHECK_FALSE(b.can(generalization, package, base));
    CHECK_FALSE(b.can(realization, base, other));
    CHECK_FALSE(b.can(realization, contract, base));
    CHECK_FALSE(b.can(realization, contract, parentContract));
    CHECK(b.can(realization, derived, contract));

    b.connect(generalization, derived, base);
    CHECK_FALSE(b.can(generalization, derived, base));  // already there
    CHECK_FALSE(b.can(generalization, derived, other)); // a second superclass
    CHECK_FALSE(b.can(generalization, base, derived));  // a cycle
    b.connect(generalization, other, derived);
    CHECK_FALSE(b.can(generalization, base, other)); // a longer cycle
    // Interfaces may have several general ones.
    b.connect(generalization, contract, parentContract);
    CHECK(b.can(generalization, contract, b.show(b.interfaceType("Second"))));
    b.connect(realization, derived, contract);
    CHECK_FALSE(b.can(realization, derived, contract));

    const ViewId leaf = b.show(b.add(K::Class, b.root(), "Leaf", ClassifierData{false, true}));
    CHECK_FALSE(b.can(generalization, b.show(b.cls("New")), leaf));

    for (const char* tool : {"class.association", "class.aggregation", "class.composition"}) {
        CHECK(b.can(tool, base, contract));
        CHECK(b.can(tool, base, base)); // a tree
        CHECK_FALSE(b.can(tool, base, package));
        CHECK_FALSE(b.can(tool, comment, base));
    }
    CHECK(b.can("class.dependency", package, base));
    CHECK_FALSE(b.can("class.dependency", base, base));
    CHECK_FALSE(b.can("class.dependency", comment, base));
    CHECK_FALSE(b.can("class.anchor", base, other));
    CHECK_FALSE(b.can("class.unknown", base, other));
    CHECK_FALSE(b.can("class.association", base, {}));
    CHECK_FALSE(b.can("class.association", base, ViewId{98765}));

    // createEdge() alone does not make them either.
    const Project before = b.project;
    b.change([&](Transaction& tx) {
        CHECK_FALSE(b.type.createEdge(tx, b.diagram, {generalization, base, other, {}, {}}));
        return true;
    });
    CHECK(b.project == before);
}

TEST_CASE("drawing a relationship that is only hidden shows it again") {
    Bench b;
    const ElementId derived = b.cls("Derived");
    const ElementId base = b.cls("Base");
    const ElementId line = b.extend(derived, base);
    const ViewId from = b.show(derived);
    const ViewId to = b.show(base);
    const ViewId view = b.connect("class.generalization", from, to);
    CHECK(b.edge(view).element == line);
    CHECK_FALSE(b.can("class.generalization", from, to));
}

TEST_CASE("moving a line end follows the same rules") {
    Bench b;
    const ViewId derived = b.show(b.cls("Derived"));
    const ViewId base = b.show(b.cls("Base"));
    const ViewId other = b.show(b.cls("Other"));
    const ViewId contract = b.show(b.interfaceType("Contract"));
    const ViewId line = b.connect("class.generalization", derived, base);
    const ViewId part = b.connect("class.composition", base, other);
    const auto canMove = [&](ViewId edge, EdgeSide side, ViewId node) {
        const Project before = b.project;
        const bool result = b.type.canReconnect(b.project, b.diagram, edge, side, node);
        CHECK(b.project == before);
        return result;
    };
    CHECK(canMove(line, EdgeSide::Target, other)); // the only superclass is replaced
    CHECK_FALSE(canMove(line, EdgeSide::Target, contract));
    CHECK_FALSE(canMove(line, EdgeSide::Target, derived));
    CHECK(canMove(part, EdgeSide::Source, contract));

    b.change([&](Transaction& tx) { return b.type.reconnect(tx, b.diagram, line, EdgeSide::Target, other); });
    CHECK(b.elementOf(line).as<RelationshipData>().target == b.node(other).element);

    // The model would have the same generalization twice.
    const ViewId x = b.show(b.interfaceType("X"));
    const ViewId y = b.show(b.interfaceType("Y"));
    const ViewId toX = b.connect("class.generalization", contract, x);
    b.connect("class.generalization", contract, y);
    CHECK_FALSE(canMove(toX, EdgeSide::Target, y));
}

// --- Comments ----------------------------------------------------------------

TEST_CASE("the line of a comment follows its annotated elements") {
    Bench b;
    const ViewId order = b.show(b.cls("Order"));
    const ViewId item = b.show(b.cls("Item"));
    const ViewId comment = b.create("class.comment");
    const auto annotated = [&] { return b.elementOf(comment).as<CommentData>().annotatedElements; };
    const ViewId line = b.connect("class.anchor", order, comment); // drawn from the class
    CHECK_FALSE(b.edge(line).element);
    CHECK(b.edge(line).source == comment);
    CHECK(b.edge(line).target == order);
    CHECK(annotated() == std::vector<ElementId>{b.node(order).element});
    CHECK(b.type.edgeAppearance(b.project, b.edge(line)).dashed);
    CHECK_FALSE(b.can("class.anchor", comment, order));
    CHECK(buildScene(b.project, b.views(), b.type, FixedTextMeasurer()).edge(line));

    // Its end can be moved.
    CHECK_FALSE(b.type.canReconnect(b.project, b.diagram, line, EdgeSide::Source, item));
    CHECK_FALSE(b.type.canReconnect(b.project, b.diagram, line, EdgeSide::Target, comment));
    REQUIRE(b.type.canReconnect(b.project, b.diagram, line, EdgeSide::Target, item));
    b.change([&](Transaction& tx) { return b.type.reconnect(tx, b.diagram, line, EdgeSide::Target, item); });
    CHECK(annotated() == std::vector<ElementId>{b.node(item).element});
    CHECK(b.edge(line).target == item);

    SUBCASE("detached in the menu") {
        b.runAction(line, "detach_comment");
        CHECK(annotated().empty());
        CHECK(b.views().edges.empty());
    }
    SUBCASE("detached elsewhere") {
        b.change([&](Transaction& tx) {
            tx.edit(b.node(comment).element).as<CommentData>().annotatedElements.clear();
            b.type.normalize(tx, b.diagram);
            return true;
        });
        CHECK(b.views().edges.empty());
    }
    SUBCASE("still attached") {
        const Project before = b.project;
        b.change([&](Transaction& tx) {
            b.type.normalize(tx, b.diagram);
            return true;
        });
        CHECK(b.project == before);
    }
}

// --- Dropping and packages ---------------------------------------------------

TEST_CASE("a dropped element brings its lines") {
    Bench b;
    const ElementId order = b.cls("Order");
    const ElementId base = b.cls("Base");
    const ElementId item = b.cls("Item");
    const ElementId hidden = b.cls("Hidden");
    const ElementId contract = b.interfaceType("Contract");
    b.extend(order, base);
    b.realize(order, contract);
    b.extend(hidden, order);
    const ElementId items = b.change([&](Transaction& tx) { return createAssociation(tx, b.root(), order, item); });
    b.change([&](Transaction& tx) { return createAssociation(tx, b.root(), order, order); }); // to itself
    const ElementId note = b.add(K::Comment, b.root(), {}, CommentData{"!", {order}});
    for (const ElementId id : {base, item, contract, note})
        b.drop(id);
    CHECK(b.views().edges.empty());

    const Project before = b.project;
    const ViewId view = b.drop(order, {300, 200});
    CHECK(b.node(view).bounds.pos == Vec2{300, 200});
    CHECK(b.views().edges.size() == 5);
    for (const auto& [id, edge] : b.views().edges)
        if (edge.element == items) {
            CHECK(b.node(edge.source).element == order);
            CHECK(b.node(edge.target).element == item);
        }
    const Project after = b.project;
    CHECK(b.drop(order) == view); // already shown
    CHECK(b.project == after);
    b.stack.undo(b.project);
    CHECK(b.project == before);
}

TEST_CASE("what can be dropped") {
    Bench b;
    const ElementId order = b.cls("Order");
    CHECK_FALSE(b.drop(b.root()));
    CHECK_FALSE(b.drop(b.op(order, "pay")));
    CHECK_FALSE(b.drop(b.add(K::UseCase, b.root(), "Buy")));
    CHECK_FALSE(b.drop(ElementId{98765}));
    CHECK(b.drop(b.primitive("String")));
    // A relationship needs both of its ends.
    const ElementId base = b.cls("Base");
    const ElementId line = b.extend(order, base);
    b.show(order);
    CHECK_FALSE(b.drop(line));
    b.show(base);
    const ViewId view = b.drop(line);
    REQUIRE(view);
    CHECK(b.edge(view).element == line);
    CHECK(b.drop(line) == view);
}

TEST_CASE("packages contain what is created and dropped in them") {
    Bench b;
    const ViewId package = b.create("class.package", {0, 0});
    const ElementId packageId = b.node(package).element;
    const ViewId inside = b.create("class.class", {20, 50}, package);
    CHECK(b.elementOf(inside).owner == packageId);
    CHECK(b.node(inside).parent == package);
    CHECK(b.elementOf(b.create("class.class", {500, 500})).name == "Class"); // free in the other package

    const ViewId own = b.drop(b.add(K::Class, packageId, "Own"), {40, 60});
    CHECK(b.node(own).parent == package);
    // Dropping shows an element, it does not move it in the model.
    const ElementId foreign = b.cls("Foreign");
    CHECK_FALSE(b.node(b.drop(foreign, {40, 60})).parent);
    CHECK(b.project.get(foreign).owner == b.root());
}

TEST_CASE("nodes move into and out of packages") {
    Bench b;
    const ViewId package = b.create("class.package");
    const ElementId packageId = b.node(package).element;
    const ViewId order = b.show(b.cls("Order"));
    const Project before = b.project;
    REQUIRE(b.reparent(order, package));
    CHECK(b.elementOf(order).owner == packageId);
    CHECK(b.node(order).parent == package);
    b.stack.undo(b.project);
    CHECK(b.project == before);
    b.stack.redo(b.project);
    CHECK_FALSE(b.reparent(order, package)); // nothing to do
    REQUIRE(b.reparent(order, {}));
    CHECK(b.elementOf(order).owner == b.root());
    CHECK_FALSE(b.node(order).parent);

    CHECK_FALSE(b.reparent(package, order)); // a class is no container
    const ViewId inner = b.create("class.package", {}, package);
    CHECK_FALSE(b.reparent(package, inner));
    const ViewId again = b.show(packageId); // a second node of the same package
    CHECK_FALSE(b.reparent(package, again));
    CHECK_FALSE(b.reparent(ViewId{98765}, package));
}

// --- Menu --------------------------------------------------------------------

TEST_CASE("quick additions") {
    Bench b;
    const ViewId order = b.show(b.cls("Order"));
    CHECK(b.runAction(order, "new_attribute"));
    CHECK(b.runAction(order, "new_attribute"));
    CHECK(b.runAction(order, "new_operation"));
    const NodeContent content = b.type.describe(b.project, b.node(order));
    CHECK(texts(content.compartments[1]) == std::vector<std::string>{"- attribute", "- attribute2"});
    CHECK(texts(content.compartments[2]) == std::vector<std::string>{"+ operation()"});

    const ViewId color = b.show(b.add(K::Enumeration, b.root(), "Color"));
    CHECK(b.runAction(color, "new_literal"));
    CHECK(texts(b.type.describe(b.project, b.node(color)).compartments[1]) == std::vector<std::string>{"literal"});

    const auto has = [&](ViewId view, const char* name) {
        return b.action(b.type.menuActions(b.project, b.views(), view), name) != nullptr;
    };
    CHECK_FALSE(has(order, "new_literal"));
    CHECK_FALSE(has(color, "new_attribute"));
    const ViewId signal = b.create("class.signal");
    CHECK(has(signal, "new_attribute"));
    CHECK_FALSE(has(signal, "new_operation"));
    const ViewId package = b.create("class.package");
    CHECK_FALSE(has(package, "new_attribute"));
    CHECK(has(package, "show_lines"));
    CHECK(b.type.menuActions(b.project, b.views(), ViewId{98765}).empty());

    // All of them are translated.
    for (const auto& [id, node] : b.views().nodes)
        for (const MenuAction& action : b.type.menuActions(b.project, b.views(), id))
            for (const std::string& language : translator().languages())
                CHECK(translator().texts(language).contains(action.labelKey));
}

TEST_CASE("missing lines are offered and shown") {
    Bench b;
    const ElementId order = b.cls("Order");
    const ElementId base = b.cls("Base");
    b.extend(order, base);
    b.add(K::Dependency, b.root(), {}, RelationshipData{base, order});
    const ViewId view = b.show(order);
    const auto enabled = [&] {
        return b.action(b.type.menuActions(b.project, b.views(), view), "show_lines")->enabled;
    };
    CHECK_FALSE(enabled()); // the other end is not on the diagram
    b.show(base);
    CHECK(enabled());
    CHECK(b.runAction(view, "show_lines"));
    CHECK(b.views().edges.size() == 2);
    CHECK_FALSE(enabled());
}

TEST_CASE("a second superclass can be drawn only if CLS-01 is relaxed") {
    Bench b;
    const ViewId derived = b.create("class.class"), first = b.create("class.class"), second = b.create("class.class");
    b.connect("class.generalization", derived, first);
    CHECK_FALSE(b.can("class.generalization", derived, second));
    b.type.setRelaxedRules({"CLS-01"});
    b.connect("class.generalization", derived, second);
    CHECK_FALSE(b.can("class.generalization", second, derived)); // still no cycle
    b.type.setRelaxedRules({});
    CHECK_FALSE(b.can("class.generalization", derived, b.create("class.class")));
}

TEST_CASE("a wrong generalization can become a realization") {
    Bench b;
    const ElementId list = b.cls("List");
    const ElementId iterable = b.interfaceType("Iterable");
    const ElementId line = b.extend(list, iterable); // for example imported
    b.show(iterable);
    b.drop(list);
    REQUIRE(b.views().edges.size() == 1);
    const ViewId view = b.views().edges.begin()->first;
    CHECK(b.runAction(view, "to_realization"));
    CHECK_FALSE(b.project.find(line));
    CHECK(b.elementOf(view).kind == K::InterfaceRealization);
    CHECK(b.type.menuActions(b.project, b.views(), view).empty());
}

TEST_CASE("the class diagram survives damaged views and models") {
    Bench b;
    const ElementId missing{98765};
    const ElementId line = b.add(K::Association, b.root(), "broken",
                                 AssociationData{{missing, b.primitive("String")}, false});
    const ElementId wrong = b.add(K::Generalization, b.root(), {}, RelationshipData{missing, line});
    const ViewId ghost = b.show(missing);
    const ViewId real = b.show(b.cls("A"));
    const ViewId comment = b.show(b.add(K::Comment, b.root(), {}, CommentData{"", {missing, missing}}));
    for (const ElementId element : {line, wrong, missing, ElementId{}})
        b.change([&](Transaction& tx) { return tx.addEdge(b.diagram, element, ghost, real).id; });
    test::RecordingPainter painter;
    for (const auto& [id, node] : b.views().nodes) {
        b.type.drawNode(painter, b.project, b.views(), node);
        b.type.menuActions(b.project, b.views(), id);
    }
    std::vector<ViewId> edges;
    for (const auto& [id, edge] : b.views().edges) {
        b.type.edgeAppearance(b.project, edge);
        b.type.edgeLabels(b.project, edge);
        b.type.menuActions(b.project, b.views(), id);
        edges.push_back(id);
    }
    for (const ViewId id : edges) // replaces the views while it tries, so not in the loop above
        for (const EdgeSide side : {EdgeSide::Source, EdgeSide::Target})
            b.type.canReconnect(b.project, b.diagram, id, side, comment);
    for (const Tool& tool : b.type.tools())
        if (tool.isEdge)
            CHECK_FALSE(b.can(tool.id, ghost, real));
    CHECK_FALSE(b.drop(line));
    b.change([&](Transaction& tx) {
        b.type.normalize(tx, b.diagram);
        return true;
    });
    CHECK(b.views().edges.size() == 3); // without the false comment line
}
