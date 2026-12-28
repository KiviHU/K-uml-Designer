#include "core/command/model_edits.h"
#include "core/query/query.h"
#include "core/query/uml_text.h"
#include "core/sample.h"
#include "ui/dialogs/draft.h"
#include "ui/dialogs/form.h"
#include "ui/dialogs/properties_dialog.h"
#include "ui/panels/panel.h"

#include "headless.h"

#include <doctest/doctest.h>
#include <imgui_internal.h> // ActivateItemByID, ImHashStr

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>

using namespace kuml;

namespace {

ElementId named(const Project& project, ElementKind kind, const std::string& name) {
    for (const auto& [id, element] : project.elements())
        if (element.kind == kind && element.name == name)
            return id;
    return {};
}

ImGuiWindow* windowWith(std::string_view part) {
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (window->WasActive && std::string_view(window->Name).find(part) != std::string_view::npos)
            return window;
    return nullptr;
}

// As wide as its text, like a class.
class TextType : public DiagramType {
public:
    explicit TextType(DiagramKind kind) : kind_(kind) {}
    DiagramKind kind() const override { return kind_; }
    std::vector<Tool> tools() const override { return {}; }
    NodeContent describe(const Project& project, const NodeView& node) const override {
        NodeContent content;
        const Element* e = project.find(node.element);
        std::size_t longest = e ? e->name.size() : 0;
        if (e)
            for (const ElementId child : e->children)
                longest = std::max(longest, toUmlText(project, child).size());
        content.minSize = {static_cast<float>(longest) * 10.0f, 40.0f};
        return content;
    }
    void drawNode(Painter&, const Project&, const Diagram&, const NodeView&) const override {}
    EdgeAppearance edgeAppearance(const Project&, const EdgeView&) const override { return {}; }
    std::vector<EdgeLabel> edgeLabels(const Project&, const EdgeView&) const override { return {}; }
    ViewId createNode(Transaction&, DiagramId, const std::string&, Vec2, ViewId) const override { return {}; }
    bool canConnect(const Project&, const Diagram&, const EdgeRequest&) const override { return false; }
    ViewId createEdge(Transaction&, DiagramId, const EdgeRequest&) const override { return {}; }
    ViewId dropElement(Transaction&, DiagramId, ElementId, Vec2) const override { return {}; }

private:
    DiagramKind kind_;
};

struct Fixture {
    Fixture() {
        context.project = makeSampleProject();
        for (const auto& [id, diagram] : context.project.diagrams())
            if (diagram.kind == DiagramKind::Class)
                context.selection.diagram = id;
        order = named(context.project, ElementKind::Class, "Order");
        original = context.project;
    }

    void frames(int count = 1) {
        for (int i = 0; i < count; ++i)
            ui.frame(content);
    }

    // The id of an item from the names on the way to it.
    ImGuiID item(std::initializer_list<std::string> path) const {
        const ImGuiWindow* window = windowWith(where);
        REQUIRE(window);
        ImGuiID id = window->ID;
        for (const std::string& name : path)
            id = ImHashStr(name.c_str(), 0, id);
        return id;
    }
    std::string of(ElementId id) const { return std::to_string(id.value); }

    void press(ImGuiID id) {
        ImGui::ClearActiveID(); // a mouse click takes the focus from a text field, too
        frames();
        ImGui::ActivateItemByID(id);
        frames(3);
    }
    void key(ImGuiKeyChord chord) {
        ui.keys(chord, true);
        frames();
        ui.keys(chord, false);
        frames();
    }
    // One character per frame, as from a keyboard.
    void write(std::string_view text) {
        key(ImGuiMod_Ctrl | ImGuiKey_A);
        key(ImGuiKey_Delete);
        for (const char c : text) {
            ImGui::GetIO().AddInputCharacter(static_cast<unsigned char>(c));
            frames();
        }
    }
    void enter(ImGuiID id, std::string_view text) {
        press(id);
        REQUIRE(ImGui::GetActiveID() == id);
        write(text);
        key(ImGuiKey_Enter);
    }
    // Opens a chooser, searches and takes the first entry.
    void choose(ImGuiID id, std::string_view text) {
        press(id);
        for (const char c : text)
            ImGui::GetIO().AddInputCharacter(static_cast<unsigned char>(c));
        frames(2);
        key(ImGuiKey_Enter);
        frames(2);
    }
    void select(ElementId id) {
        context.selection.element = id;
        frames(2);
    }
    void undoAll() {
        while (context.stack.canUndo())
            context.stack.undo(context.project);
    }
    int steps() { // number of undo steps
        Project copy = context.project;
        CommandStack stack = context.stack;
        int count = 0;
        for (; stack.canUndo(); ++count)
            stack.undo(copy);
        return count;
    }
    const Element& get(ElementId id) const { return context.project.get(id); }

    test::Headless ui;
    AppContext context;
    Project original;
    ElementId order;
    std::string where = "test";
    std::unique_ptr<Panel> panel = createPropertiesPanel();
    std::function<void()> content = [this] { panel->draw(context); };
};

struct DialogFixture : Fixture {
    DialogFixture() {
        content = [this] { drawPropertiesDialog(context); };
        where = "/body";
    }
    ~DialogFixture() { frames(); }

    void open(ElementId element) {
        for (const auto& [id, diagram] : context.project.diagrams()) {
            for (const auto& [view, node] : diagram.nodes)
                if (node.element == element)
                    context.openProperties = view;
            for (const auto& [view, edge] : diagram.edges)
                if (edge.element == element)
                    context.openProperties = view;
        }
        REQUIRE(context.openProperties);
        frames(3);
        REQUIRE(isOpen());
    }
    bool isOpen() const { return windowWith("###properties_dialog") != nullptr; }
    void button(const char* name) {
        const ImGuiWindow* window = nullptr;
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->WasActive && std::string_view(w->Name).ends_with("###properties_dialog"))
                window = w;
        REQUIRE(window);
        press(ImHashStr(name, 0, window->ID));
    }
};

} // namespace

TEST_CASE("the panel draws every kind of element in every language, narrow and wide") {
    Fixture f;
    // One of each kind, without any data, below a class.
    {
        Transaction tx(f.context.project);
        for (int i = 0; i <= static_cast<int>(ElementKind::InteractionUse); ++i)
            tx.create(static_cast<ElementKind>(i), f.order);
        tx.commit(f.context.stack, "test");
    }
    const Project before = f.context.project;
    const std::size_t revision = f.context.stack.revision();
    for (const char* language : {"en", "de", "hu"})
        for (const ThemeId theme : {ThemeId::Dark, ThemeId::Light})
            for (const float width : {190.0f, 330.0f, 580.0f}) {
                translator().setLanguage(language);
                f.context.settings.theme = theme;
                applyTheme(f.context.settings);
                f.content = [&] {
                    if (ImGui::BeginChild("sized", {width, 0}))
                        f.panel->draw(f.context);
                    ImGui::EndChild();
                };
                for (const auto& [id, element] : before.elements()) {
                    f.select(id);
                    f.frames();
                    const ImGuiWindow* window = windowWith("/sized");
                    REQUIRE(window);
                    CAPTURE(language);
                    CAPTURE(width);
                    CAPTURE(kindName(element.kind));
                    // Nothing sticks out to the right, so nothing is cut off.
                    if (width > 200.0f)
                        CHECK(window->ContentSize.x <= window->WorkRect.GetWidth() + 1.0f);
                }
            }
    CHECK(f.context.stack.revision() == revision); // looking changes nothing
    CHECK(f.context.project == before);
}

TEST_CASE("every element of the sample can be edited and undone") {
    Fixture f;
    for (const auto& [id, element] : f.original.elements()) {
        CAPTURE(kindName(element.kind));
        CAPTURE(element.name);
        f.select(id);
        f.enter(f.item({f.of(id), "properties.stereotype", "##text"}), "mark");
        CHECK(f.get(id).stereotype == "mark");
        CHECK(f.steps() == 1);
        f.undoAll();
        CHECK(f.context.project == f.original);
    }
}

TEST_CASE("typing a name is one undo step and nodes follow their text") {
    Fixture f;
    f.context.diagramTypes.add(std::make_unique<TextType>(DiagramKind::Class));
    f.select(f.order);
    const ImGuiID name = f.item({f.of(f.order), "properties.name", "##text"});
    f.press(name);
    f.write("AVeryLongNameForAnOrderThatNeedsSpace");
    CHECK(f.get(f.order).name == "AVeryLongNameForAnOrderThatNeedsSpace"); // already while typing
    f.key(ImGuiKey_Enter);
    CHECK(f.steps() == 1);
    for (const auto& [id, node] : f.context.project.get(f.context.selection.diagram).nodes)
        if (node.element == f.order)
            CHECK(node.bounds.size.x >= 370.0f);

    // A second visit is a second step.
    f.enter(name, "Order2");
    CHECK(f.steps() == 2);
    f.context.stack.undo(f.context.project);
    CHECK(f.get(f.order).name == "AVeryLongNameForAnOrderThatNeedsSpace");
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("a multiplicity is written when it is complete and nonsense is refused") {
    Fixture f;
    const ElementId number = named(f.context.project, ElementKind::Property, "number");
    f.select(number);
    const ImGuiID field = f.item({f.of(number), "properties.multiplicity", "##text"});
    f.enter(field, "5..2");
    CHECK_FALSE(f.get(number).as<PropertyData>().multiplicity);
    CHECK(f.steps() == 0);
    f.enter(field, "2..5");
    CHECK(f.get(number).as<PropertyData>().multiplicity == Multiplicity{2, 5});
    CHECK(f.steps() == 1);
    f.enter(field, "");
    CHECK_FALSE(f.get(number).as<PropertyData>().multiplicity);

    f.enter(field, "nonsense");
    f.press(f.item({f.of(number), "properties.multiplicity", "problem", tr("properties.revert")}));
    f.enter(field, "*");
    CHECK(f.get(number).as<PropertyData>().multiplicity == Multiplicity{0, std::nullopt});
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("operations and attributes are typed as UML text") {
    Fixture f;
    f.select(f.order);
    const ElementId pay = named(f.context.project, ElementKind::Operation, "pay");
    f.enter(f.item({f.of(f.order), "properties.operations", f.of(pay), "##text"}), "# pay(amount : Real, id : Integer) : Boolean {query}");
    CHECK(toUmlText(f.context.project, pay) == "# pay(amount : Real, id : Integer) : Boolean {query}");
    CHECK(f.steps() == 1);

    // Adding keeps the focus in the line for the next one.
    f.enter(f.item({f.of(f.order), "properties.attributes", "new", "##text"}), "- a : String");
    f.frames(2);
    f.write("- b : Real[*]");
    f.key(ImGuiKey_Enter);
    const ElementId a = named(f.context.project, ElementKind::Property, "a");
    const ElementId b = named(f.context.project, ElementKind::Property, "b");
    REQUIRE(a);
    REQUIRE(b);
    CHECK(toUmlText(f.context.project, b) == "- b : Real[*]");
    CHECK(f.steps() == 3);

    // Order, deletion and details.
    f.press(f.item({f.of(f.order), "properties.attributes", f.of(b), "up"}));
    const auto position = [&](ElementId id) { return std::ranges::find(f.get(f.order).children, id) - f.get(f.order).children.begin(); };
    CHECK(position(b) < position(a));
    f.press(f.item({f.of(f.order), "properties.attributes", f.of(b), "down"}));
    CHECK(position(a) < position(b));
    f.press(f.item({f.of(f.order), "properties.attributes", f.of(a), "erase"}));
    CHECK_FALSE(f.context.project.find(a));
    f.press(f.item({f.of(f.order), "properties.attributes", f.of(b), "details"}));
    f.press(f.item({f.of(f.order), "properties.attributes", f.of(b), f.of(b), "properties.static", "##flag"}));
    CHECK(f.get(b).as<PropertyData>().isStatic);
    f.press(f.item({f.of(f.order), "properties.operations", "new", "###add"}));
    CHECK(named(f.context.project, ElementKind::Operation, "operation1"));
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("an unknown type is created or chosen in the same undo step") {
    Fixture f;
    f.select(f.order);
    const std::string id = f.of(f.order);
    const ImGuiID line = f.item({id, "properties.attributes", "new", "##text"});
    f.enter(line, "- price : Money");
    CHECK(f.steps() == 0);
    f.press(f.item({id, "properties.attributes", "new", "problem", "Money", "###properties.type.create_data_type"}));
    const ElementId money = named(f.context.project, ElementKind::DataType, "Money");
    REQUIRE(money);
    CHECK(f.get(named(f.context.project, ElementKind::Property, "price")).as<PropertyData>().type == money);
    CHECK(f.steps() == 1);

    f.enter(line, "- count : int");
    f.choose(f.item({id, "properties.attributes", "new", "problem", "int", "##answer"}), "integ");
    const ElementId count = named(f.context.project, ElementKind::Property, "count");
    REQUIRE(count);
    CHECK(toUmlText(f.context.project, count) == "- count : Integer");
    CHECK(f.steps() == 2);
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("a field that disappears keeps what was typed, unless the model has changed") {
    Fixture f;
    const ElementId number = named(f.context.project, ElementKind::Property, "number");
    const auto type = [&](const char* text) {
        f.select(number);
        f.press(f.item({f.of(number), "properties.multiplicity", "##text"}));
        f.write(text);
    };
    type("3");
    f.select(f.order); // without leaving the field first
    f.frames(2);
    CHECK(f.get(number).as<PropertyData>().multiplicity == Multiplicity{3, 3});

    type("4");
    {
        Transaction tx(f.context.project);
        tx.edit(number).as<PropertyData>().multiplicity = Multiplicity{7, 7};
        tx.commit(f.context.stack, "test");
    }
    f.key(ImGuiKey_Enter);
    CHECK(f.get(number).as<PropertyData>().multiplicity == Multiplicity{7, 7});

    type("5");
    {
        Transaction tx(f.context.project);
        eraseElement(tx, number);
        tx.commit(f.context.stack, "test");
    }
    f.frames(4);
    CHECK_FALSE(f.context.project.find(number));

    // The same for a text that is written while it is typed.
    f.select(f.order);
    f.press(f.item({f.of(f.order), "properties.name", "##text"}));
    f.write("A");
    {
        Transaction tx(f.context.project);
        tx.edit(f.order).name = "Other";
        tx.commit(f.context.stack, "test");
    }
    ImGui::GetIO().AddInputCharacter('B');
    f.frames(2);
    f.key(ImGuiKey_Enter);
    CHECK(f.get(f.order).name == "Other");
    f.undoAll();
    f.frames(3);
    CHECK(f.context.project == f.original);
}

TEST_CASE("the diamond is stored at the other end of the association") {
    Fixture f;
    const ElementId places = named(f.context.project, ElementKind::Association, "places");
    const auto ends = f.get(places).as<AssociationData>().memberEnds;
    f.select(places);
    f.press(f.item({f.of(places), "first", "properties.aggregation", "##option"}));
    // The third entry of the open list.
    const ImGuiWindow* list = windowWith("##Combo_");
    REQUIRE(list);
    f.press(ImHashStr("###2", 0, list->ID));
    CHECK(f.get(ends[0]).as<PropertyData>().aggregation == Aggregation::None);
    CHECK(f.get(ends[1]).as<PropertyData>().aggregation == Aggregation::Composite);

    // The class at the opposite end can own an end, which is no attribute then.
    f.press(f.item({f.of(places), "second", "properties.owner", "##option"}));
    list = windowWith("##Combo_");
    REQUIRE(list);
    f.press(ImHashStr("###1", 0, list->ID));
    const ElementId customer = named(f.context.project, ElementKind::Class, "Customer");
    CHECK(f.get(ends[1]).owner == customer);
    f.select(customer);
    CHECK(f.context.project.find(ends[1]));
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("a message offers the accessible operations and creates new ones") {
    Fixture f;
    const ElementId message = named(f.context.project, ElementKind::Message, "addItem");
    f.select(message);
    const ImGuiID operation = f.item({f.of(message), "properties.operation", "##choice"});
    const auto signature = [&] { return f.get(message).as<MessageData>().signature; };
    f.choose(operation, "recalc"); // private
    CHECK(signature() == named(f.context.project, ElementKind::Operation, "addItem"));
    CHECK(windowWith("##Combo_"));
    f.key(ImGuiKey_Escape);
    f.frames(2);
    CHECK_FALSE(windowWith("##Combo_"));
    f.choose(operation, "pay");
    CHECK(signature() == named(f.context.project, ElementKind::Operation, "pay"));
    CHECK(f.get(message).name == "pay");

    f.press(operation);
    const ImGuiWindow* list = windowWith("##Combo_");
    REQUIRE(list);
    f.press(ImHashStr("###new", 0, list->ID));
    const ImGuiID text = ImHashStr("##new", 0, list->ID);
    f.enter(text, "cancel(reason : Strin)"); // refused: no such type
    CHECK_FALSE(named(f.context.project, ElementKind::Operation, "cancel"));
    f.enter(text, "cancel(reason : String)");
    f.frames(2);
    const ElementId cancel = named(f.context.project, ElementKind::Operation, "cancel");
    REQUIRE(cancel);
    CHECK(f.get(cancel).owner == f.order);
    CHECK(signature() == cancel);
    CHECK(f.steps() == 2);

    f.enter(f.item({f.of(message), "properties.arguments", "##text"}), "f(1, 2), x");
    CHECK(f.get(message).as<MessageData>().arguments == std::vector<std::string>{"f(1, 2)", "x"});
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("transitions have guards and triggers") {
    Fixture f;
    ElementId transition;
    for (const auto& [id, element] : f.context.project.elements())
        if (const auto* t = element.tryAs<TransitionData>(); t && !t->triggers.empty())
            transition = id;
    f.select(transition);
    const auto data = [&]() -> const TransitionData& { return f.get(transition).as<TransitionData>(); };
    f.enter(f.item({f.of(transition), "properties.guard", "##text"}), "[total > 5]");
    CHECK(data().guard == "total > 5");
    f.press(f.item({f.of(transition), "triggers", "###add"}));
    REQUIRE(data().triggers.size() == 2);
    ImGuiID row = f.item({f.of(transition), "triggers"});
    const int index = 1;
    row = ImHashData(&index, sizeof index, row);
    f.choose(ImHashStr("##event", 0, row), "recalc"); // private, but its own
    CHECK(data().triggers[1].event == named(f.context.project, ElementKind::Operation, "recalculate"));
    f.press(ImHashStr("up", 0, row));
    CHECK(data().triggers[0].event == named(f.context.project, ElementKind::Operation, "recalculate"));
    f.press(ImHashStr("erase", 0, row));
    CHECK(data().triggers.size() == 1);
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("the special fields of the other kinds are written") {
    Fixture f;
    using K = ElementKind;
    ElementId comment, extend, point, fragment, operand, pseudostate, use, node, partition, status;
    {
        Transaction tx(f.context.project);
        const ElementId root = f.context.project.root();
        const ElementId interaction = named(f.context.project, K::Interaction, "Add item");
        const ElementId activity = named(f.context.project, K::Activity, "Checkout");
        comment = tx.create(K::Comment, root).id;
        const ElementId buy = named(f.context.project, K::UseCase, "Place order");
        point = tx.create(K::ExtensionPoint, buy, "discount").id;
        extend = tx.create(K::Extend, buy).id;
        tx.edit(extend).as<ExtendData>().target = buy;
        fragment = tx.create(K::CombinedFragment, interaction).id;
        operand = tx.create(K::InteractionOperand, fragment).id;
        use = tx.create(K::InteractionUse, interaction).id;
        tx.create(K::Interaction, root, "Pay later");
        node = tx.create(K::ObjectNode, activity, "cart").id;
        partition = tx.create(K::ActivityPartition, activity, "Shop").id;
        pseudostate = tx.create(K::Pseudostate, root).id;
        status = tx.create(K::Enumeration, root, "Status").id;
        tx.create(K::Package, root, "sales");
        tx.commit(f.context.stack, "test");
    }
    const Project before = f.context.project;
    const auto text = [&](ElementId id, const char* field, const char* value) {
        f.select(id);
        f.enter(f.item({f.of(id), field, "##text"}), value);
    };
    const auto choose = [&](ElementId id, const char* field, const char* value, const char* control = "##choice") {
        f.select(id);
        f.choose(f.item({f.of(id), field, control}), value);
    };
    const auto option = [&](ElementId id, const char* field, int index) {
        f.select(id);
        f.press(f.item({f.of(id), field, "##option"}));
        const ImGuiWindow* list = windowWith("##Combo_");
        REQUIRE(list);
        f.press(ImHashStr(("###" + std::to_string(index)).c_str(), 0, list->ID));
        f.frames(2);
    };
    const Project& p = f.context.project;

    const ElementId open = named(p, K::State, "Open");
    text(open, "properties.entry", "a()");
    text(open, "properties.do", "b()");
    text(open, "properties.exit", "c()");
    CHECK(p.get(open).as<StateData>() == StateData{"a()", "b()", "c()", {}});
    text(extend, "properties.condition", "is new");
    choose(extend, "properties.extension_points", "disc", "##add");
    CHECK(p.get(extend).as<ExtendData>().condition == "is new");
    CHECK(p.get(extend).as<ExtendData>().extensionPoints == std::vector{point});
    option(pseudostate, "properties.kind", 1);
    CHECK(p.get(pseudostate).as<PseudostateData>().kind == PseudostateKind::Choice);

    option(fragment, "properties.operator", 2);
    CHECK(p.get(fragment).as<CombinedFragmentData>().interactionOperator == InteractionOperator::Loop);
    text(operand, "properties.guard", "[more]");
    text(operand, "properties.loop_min", "1");
    text(operand, "properties.loop_max", "-2"); // refused
    CHECK(p.get(operand).as<OperandData>() == OperandData{"more", "1", ""});
    text(operand, "properties.loop_max", "*");
    CHECK(p.get(operand).as<OperandData>().maxInt == "*");
    choose(use, "properties.refers_to", "later");
    CHECK(p.get(use).as<InteractionUseData>().refersTo == named(p, K::Interaction, "Pay later"));

    choose(node, "properties.type", "order");
    CHECK(p.get(node).as<ObjectNodeData>().type == f.order);
    choose(partition, "properties.represents", "shopper");
    CHECK(p.get(partition).as<PartitionData>().represents == named(p, K::Actor, "Shopper"));
    ElementId flow;
    for (const auto& [id, element] : p.elements())
        if (element.kind == K::ControlFlow)
            flow = id;
    text(flow, "properties.guard", "ok");
    text(flow, "properties.weight", "3");
    CHECK(toUmlText(p, flow) == "[ok] {weight=3}");
    const ElementId call = named(p, K::CallOperationAction, "pay");
    choose(call, "properties.operation", "addItem");
    CHECK(p.get(call).as<ActionData>().operation == named(p, K::Operation, "addItem"));

    const ElementId pay = named(p, K::Operation, "pay");
    choose(pay, "properties.return_type", "bool");
    text(pay, "properties.return_multiplicity", "0..1");
    CHECK(toUmlText(p, pay) == "+ pay() : Boolean[0..1]");
    choose(f.order, "properties.package", "sales");
    CHECK(qualifiedName(p, f.order) == "sales::Order");
    f.select(status);
    f.enter(f.item({f.of(status), "properties.literals", "new", "##text"}), "Open");
    CHECK(named(p, K::EnumerationLiteral, "Open"));

    f.select(comment); // Enter is a line break here, so it is left another way
    f.press(f.item({f.of(comment), "properties.body", "##text"}));
    f.write("Hello");
    f.select(f.order);
    CHECK(p.get(comment).as<CommentData>().body == "Hello");

    while (f.context.project != before && f.context.stack.canUndo())
        f.context.stack.undo(f.context.project);
    CHECK(f.context.project == before);
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("a lifeline gets its class and name together with its hidden property") {
    Fixture f;
    const ElementId line = named(f.context.project, ElementKind::Lifeline, "buyer");
    const ElementId part = f.get(line).as<LifelineData>().represents;
    f.select(line);
    f.choose(f.item({f.of(line), "properties.class", "##choice"}), "order");
    CHECK(lifelineClass(f.context.project, line) == f.order);
    f.enter(f.item({f.of(line), "properties.name", "##text"}), "client");
    CHECK(f.get(line).name == "client");
    CHECK(f.get(part).name == "client");
    CHECK(f.steps() == 2);
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("without a selection the active diagram is renamed") {
    Fixture f;
    const DiagramId diagram = f.context.selection.diagram;
    f.frames(2);
    f.enter(f.item({"diagram" + std::to_string(diagram.value), "properties.name", "##text"}), "Overview");
    CHECK(f.context.project.get(diagram).name == "Overview");
    CHECK(f.steps() == 1);
    f.undoAll();
    CHECK(f.context.project == f.original);
}

TEST_CASE("the popup changes the project with OK and Apply only") {
    DialogFixture f;
    f.open(f.order);
    const ImGuiID name = f.item({f.of(f.order), "properties.name", "##text"});
    const ImGuiID line = f.item({f.of(f.order), "properties.attributes", "new", "##text"});
    f.enter(name, "Purchase");
    f.enter(line, "- vat : Real");
    CHECK(f.context.project == f.original);
    f.button("###cancel");
    CHECK_FALSE(f.isOpen());
    CHECK(f.context.project == f.original);
    CHECK_FALSE(f.context.stack.canUndo());

    f.open(f.order);
    f.enter(name, "Purchase");
    f.enter(line, "- vat : Real");
    f.enter(line, "- price : Money");
    f.button("###ok"); // disabled: Money is unknown
    CHECK(f.isOpen());
    CHECK(f.context.project == f.original);
    f.press(f.item({f.of(f.order), "properties.attributes", "new", "problem", "Money", "###properties.type.create_class"}));
    f.button("###apply");
    CHECK(f.isOpen());
    CHECK(f.steps() == 1); // everything together
    CHECK(f.get(f.order).name == "Purchase");
    const ElementId price = named(f.context.project, ElementKind::Property, "price");
    REQUIRE(price);
    CHECK(f.get(price).as<PropertyData>().type == named(f.context.project, ElementKind::Class, "Money"));

    // What was created can be edited further.
    f.enter(f.item({f.of(f.order), "properties.attributes", f.of(price), "##text"}), "- cost : Money");
    f.button("###ok");
    CHECK_FALSE(f.isOpen());
    CHECK(f.get(price).name == "cost");
    CHECK(f.steps() == 2);
    f.undoAll();
    CHECK(f.context.project == f.original);

    f.open(f.order);
    f.button("###ok"); // no change, no step
    CHECK_FALSE(f.isOpen());
    CHECK_FALSE(f.context.stack.canUndo());
}

TEST_CASE("Escape leaves a list or a text field before it closes the popup") {
    DialogFixture f;
    f.open(f.order);
    f.press(f.item({f.of(f.order), "properties.package", "##choice"}));
    REQUIRE(windowWith("##Combo_"));
    f.key(ImGuiKey_Escape);
    f.frames(2);
    CHECK_FALSE(windowWith("##Combo_"));
    CHECK(f.isOpen());
    f.press(f.item({f.of(f.order), "properties.name", "##text"}));
    f.key(ImGuiKey_Escape);
    f.frames(2);
    CHECK(f.isOpen());
    f.key(ImGuiKey_Escape);
    f.frames(2);
    CHECK_FALSE(f.isOpen());
}

TEST_CASE("the popup does not overwrite what has changed meanwhile") {
    DialogFixture f;
    f.open(f.order);
    f.enter(f.item({f.of(f.order), "properties.name", "##text"}), "Purchase");
    {
        Transaction tx(f.context.project);
        tx.edit(f.order).documentation = "changed elsewhere";
        tx.commit(f.context.stack, "test");
    }
    const Project now = f.context.project;
    f.button("###ok");
    CHECK(f.isOpen());
    CHECK(f.context.project == now);
    f.button("###reload");
    f.enter(f.item({f.of(f.order), "properties.name", "##text"}), "Purchase");
    f.button("###apply");
    CHECK(f.get(f.order).name == "Purchase");
    CHECK(f.get(f.order).documentation == "changed elsewhere");

    {
        Transaction tx(f.context.project);
        eraseElement(tx, f.order);
        tx.commit(f.context.stack, "test");
    }
    const Project without = f.context.project;
    f.frames(2);
    f.button("###ok"); // disabled
    CHECK(f.isOpen());
    CHECK(f.context.project == without);
    f.button("###cancel");
    CHECK_FALSE(f.isOpen());
}

TEST_CASE("the popup opens for every view of the sample") {
    DialogFixture f;
    for (const auto& [id, diagram] : f.original.diagrams()) {
        for (const auto& [view, node] : diagram.nodes) {
            f.open(node.element);
            f.key(ImGuiKey_Escape);
            f.frames(2);
            CHECK_FALSE(f.isOpen());
        }
        for (const auto& [view, edge] : diagram.edges) {
            f.open(edge.element);
            f.button("###cancel");
            CHECK_FALSE(f.isOpen());
        }
    }
    f.context.openProperties = ViewId{99999};
    f.frames(2);
    CHECK_FALSE(f.isOpen());
    CHECK(f.context.project == f.original);
}

TEST_CASE("a draft maps new ids, keeps the order and finds conflicts") {
    Project project = makeSampleProject();
    const Project original = project;
    CommandStack stack;
    const ElementId order = named(project, ElementKind::Class, "Order");
    const ElementId pay = named(project, ElementKind::Operation, "pay");
    ProjectDraft draft(project);
    const auto nothing = [](Transaction&) {};
    CHECK_FALSE(draft.apply(project, stack, "test", nothing));

    ElementId type;
    ElementId attribute;
    {
        Transaction tx(draft.project());
        type = tx.create(ElementKind::Class, project.root(), "Money").id;
        attribute = tx.create(ElementKind::Property, order, "price", 0).id;
        tx.edit(attribute).as<PropertyData>().type = type;
        eraseElement(tx, pay); // used by a trigger and an action
        tx.commit(draft.stack(), "test");
    }
    // Somebody else creates an element, which gets an id the draft uses too.
    ElementId other;
    {
        Transaction tx(project);
        other = tx.create(ElementKind::Class, order, "Nested").id;
        CHECK_FALSE(tx.project().find(type) == nullptr);
    } // and takes it back, but the id stays used
    REQUIRE(draft.conflicts(project).empty());
    REQUIRE(draft.apply(project, stack, "test", nothing));
    CHECK(draft.applied(type) != other);
    CHECK(project.get(draft.applied(attribute)).as<PropertyData>().type == draft.applied(type));
    CHECK(project.get(order).children.front() == draft.applied(attribute));
    CHECK_FALSE(project.find(pay));
    CHECK_FALSE(draft.isChanged());
    stack.undo(project);
    CHECK(project == original);
    CHECK_FALSE(stack.canUndo());

    // Something new depends on what the draft erases, or its type is gone.
    ProjectDraft second(project);
    const ElementId customer = named(project, ElementKind::Class, "Customer");
    {
        Transaction tx(second.project());
        eraseElement(tx, customer);
        tx.commit(second.stack(), "test");
    }
    ProjectDraft third(project);
    {
        Transaction tx(third.project());
        tx.edit(named(project, ElementKind::Property, "number")).as<PropertyData>().type = customer;
        tx.commit(third.stack(), "test");
    }
    {
        Transaction tx(project);
        createAssociation(tx, project.root(), customer, order);
        tx.commit(stack, "test");
    }
    CHECK_FALSE(second.conflicts(project).empty());
    CHECK_FALSE(second.apply(project, stack, "test", nothing));
    CHECK(third.conflicts(project).empty());
    {
        Transaction tx(project);
        eraseElement(tx, customer);
        tx.commit(stack, "test");
    }
    CHECK_FALSE(third.apply(project, stack, "test", nothing));
}

TEST_CASE("searching ignores case, also for accented letters") {
    CHECK(matchesFilter("Árvíztűrő", "ÁRVÍZTŰRŐ"));
    CHECK(matchesFilter("ÜBER", "über"));
    CHECK(matchesFilter("Order", ""));
    CHECK_FALSE(matchesFilter("Order", "items"));
    CHECK_FALSE(matchesFilter("\xC3", "\xC5\x90")); // cut off in the middle
}
