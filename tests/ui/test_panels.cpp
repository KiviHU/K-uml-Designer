#include "core/sample.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"
#include "ui/settings/settings_window.h"

#include "headless.h"

#include <doctest/doctest.h>
#include <imgui_internal.h> // ImHashStr

#include <cstring>
#include <memory>
#include <set>
#include <string>

using namespace kuml;

namespace {

ElementId named(const Project& project, ElementKind kind, const std::string& name) {
    for (const auto& [id, element] : project.elements())
        if (element.kind == kind && element.name == name)
            return id;
    return {};
}

DiagramId diagramOf(const Project& project, DiagramKind kind) {
    for (const auto& [id, diagram] : project.diagrams())
        if (diagram.kind == kind)
            return id;
    return {};
}

// Only offers tools; the panels need nothing else.
class FakeDiagramType : public DiagramType {
public:
    DiagramKind kind() const override { return DiagramKind::Class; }
    std::vector<Tool> tools() const override {
        return {{"class.class", "element.Class"},
                {"class.association", "element.Association", true},
                {"class.interface", "element.Interface"}};
    }
    NodeContent describe(const Project&, const NodeView&) const override { return {}; }
    void drawNode(Painter&, const Project&, const Diagram&, const NodeView&) const override {}
    EdgeAppearance edgeAppearance(const Project&, const EdgeView&) const override { return {}; }
    std::vector<EdgeLabel> edgeLabels(const Project&, const EdgeView&) const override { return {}; }
    ViewId createNode(Transaction&, DiagramId, const std::string&, Vec2, ViewId) const override { return {}; }
    bool canConnect(const Project&, const Diagram&, const std::string&, ViewId, ViewId) const override { return false; }
    ViewId createEdge(Transaction&, DiagramId, const std::string&, ViewId, ViewId) const override { return {}; }
    ViewId dropElement(Transaction&, DiagramId, ElementId, Vec2) const override { return {}; }
};

class FakeRule : public Rule {
public:
    std::string id() const override { return "CLS-01"; }
    std::string titleKey() const override { return "app.title"; }
    std::string reference() const override { return "9.9.4"; }
    Severity defaultSeverity() const override { return Severity::Error; }
    void check(const Project&, std::vector<Diagnostic>&) const override {}
};

struct Fixture {
    Fixture() {
        context.project = makeSampleProject();
        context.selection.diagram = diagramOf(context.project, DiagramKind::Class);
        content = [this] { panel->draw(context); };
    }
    test::Headless ui;
    AppContext context;
    std::unique_ptr<Panel> panel;
    std::function<void()> content;
};

} // namespace

TEST_CASE("panels have unique ids and a title that keeps its identity") {
    const test::Headless ui;
    std::set<std::string> ids;
    for (const auto& panel : createPanels())
        ids.insert(panel->id());
    CHECK(ids == std::set<std::string>{"toolbox", "explorer", "diagram", "properties", "problems", "minimap"});
    const ImGuiID before = ImHashStr(windowName("explorer").c_str());
    translator().setLanguage("hu");
    CHECK(windowName("explorer") == "Modellfa###explorer");
    CHECK(ImHashStr(windowName("explorer").c_str()) == before);
}

TEST_CASE("selecting an element also selects its views on the active diagram") {
    Fixture f;
    const ElementId order = named(f.context.project, ElementKind::Class, "Order");
    selectElement(f.context, order);
    CHECK(f.context.selection.element == order);
    REQUIRE(f.context.selection.views.size() == 1);

    // Not on this diagram: the diagram stays, revealing switches it.
    const ElementId open = named(f.context.project, ElementKind::State, "Open");
    const DiagramId classes = f.context.selection.diagram;
    selectElement(f.context, open);
    CHECK(f.context.selection.diagram == classes);
    CHECK(f.context.selection.views.empty());
    revealElement(f.context, open);
    CHECK(f.context.selection.diagram == diagramOf(f.context.project, DiagramKind::StateMachine));
    CHECK(f.context.selection.element == open);
    CHECK(f.context.selection.views.size() == 1);

    // An operation is shown inside its class.
    const ElementId pay = named(f.context.project, ElementKind::Operation, "pay");
    revealElement(f.context, pay);
    CHECK(f.context.selection.diagram == classes);
    CHECK(f.context.selection.element == pay);

    selectElement(f.context, ElementId{99999});
    CHECK_FALSE(f.context.selection.element);
}

TEST_CASE("unnamed relationships are described by their ends") {
    Fixture f;
    Project& project = f.context.project;
    Transaction tx(project);
    const ElementId customer = named(project, ElementKind::Class, "Customer");
    const ElementId order = named(project, ElementKind::Class, "Order");
    Element& g = tx.create(ElementKind::Generalization, order);
    g.as<RelationshipData>() = {order, customer};
    CHECK(displayName(project, g.id) == "Order -> Customer");
    tx.edit(g.id).as<RelationshipData>().target = ElementId{99999}; // a dangling reference
    CHECK(displayName(project, g.id).empty());
    CHECK(displayName(project, ElementId{99999}).empty());
}

TEST_CASE("the explorer selects by click and follows the selection of others") {
    Fixture f;
    f.panel = createExplorerPanel();
    const ElementId customer = named(f.context.project, ElementKind::Class, "Customer");
    CHECK(f.ui.clickUntil(80, f.content, [&] { return f.context.selection.element == customer; }));

    const DiagramId classes = diagramOf(f.context.project, DiagramKind::Class);
    const DiagramId useCases = diagramOf(f.context.project, DiagramKind::UseCase);
    f.context.selection.diagram = classes;
    CHECK(f.ui.clickUntil(80, f.content, [&] { return f.context.selection.diagram == useCases; }));
    CHECK_FALSE(f.context.selection.element); // a diagram is selected instead

    // The operation is below a closed node, so it cannot be clicked yet.
    const ElementId pay = named(f.context.project, ElementKind::Operation, "pay");
    const auto paySelected = [&] { return f.context.selection.element == pay; };
    CHECK_FALSE(f.ui.clickUntil(120, f.content, paySelected));
    f.context.selection.element = pay;
    f.ui.frame(f.content);
    f.ui.frame(f.content);
    f.context.selection.clear();
    CHECK(f.ui.clickUntil(120, f.content, paySelected));
}

TEST_CASE("elements are dragged with their id as payload") {
    Fixture f;
    f.panel = createExplorerPanel();
    const ElementId customer = named(f.context.project, ElementKind::Class, "Customer");
    REQUIRE(f.ui.clickUntil(80, f.content, [&] { return f.context.selection.element == customer; }));
    ImGuiIO& io = ImGui::GetIO(); // the mouse is still on the element
    io.AddMouseButtonEvent(0, true);
    f.ui.frame(f.content);
    io.AddMousePosEvent(300, 700);
    f.ui.frame(f.content);
    f.ui.frame(f.content);
    const ImGuiPayload* payload = ImGui::GetDragDropPayload();
    REQUIRE(payload);
    CHECK(payload->IsDataType(kElementPayload));
    REQUIRE(payload->DataSize == static_cast<int>(sizeof(ElementId)));
    ElementId dragged;
    std::memcpy(&dragged, payload->Data, sizeof dragged);
    CHECK(dragged == customer);
    io.AddMouseButtonEvent(0, false);
    f.ui.frame(f.content);
}

TEST_CASE("the toolbox offers the tools of the active diagram and has one active tool") {
    Fixture f;
    f.context.diagramTypes.add(std::make_unique<FakeDiagramType>());
    f.panel = createToolboxPanel();
    for (const char* tool : {"class.interface", "class.association", "class.class", ""})
        CHECK(f.ui.clickUntil(100, f.content, [&] { return f.context.activeTool == tool; }));

    // No such tool on the other diagram.
    f.context.activeTool = "class.class";
    f.context.selection.diagram = diagramOf(f.context.project, DiagramKind::Sequence);
    f.ui.frame(f.content);
    CHECK(f.context.activeTool.empty());

    f.context.activeTool = "class.class";
    f.context.selection.diagram = {};
    f.ui.frame(f.content);
    CHECK(f.context.activeTool.empty());
}

TEST_CASE("a click on a problem selects the element and opens its diagram") {
    Fixture f;
    f.panel = createProblemsPanel();
    const ElementId open = named(f.context.project, ElementKind::State, "Open");
    f.context.diagnostics = {
        {"SM-09", Severity::Warning, "edit.create", {{"name", "x"}}, {open}, {}},
        {"REF-01", Severity::Error, "edit.delete", {}, {ElementId{99999}}, {}}, // deleted meanwhile
        {"UC-01", Severity::Info, "edit.delete", {}, {}, {}},
    };
    CHECK(f.ui.clickUntil(20, f.content, [&] { return f.context.selection.element == open; }));
    CHECK(f.context.selection.diagram == diagramOf(f.context.project, DiagramKind::StateMachine));
}

TEST_CASE("panels draw an empty project and dangling references") {
    Fixture f;
    f.context.project = Project::create();
    f.context.selection.element = ElementId{99999};
    f.context.selection.diagram = DiagramId{99999};
    for (const auto& panel : createPanels())
        f.ui.frame([&] { panel->draw(f.context); });
    CHECK(f.context.selection.element == ElementId{99999});
}

TEST_CASE("the settings window draws without and with rules") {
    Fixture f;
    bool open = true;
    const auto draw = [&] { drawSettingsWindow(f.context, open); };
    f.ui.frame(draw);
    f.ui.frame(draw);
    f.context.rules.add(std::make_unique<FakeRule>());
    f.context.settings.rules = {{"CLS-01", Severity::Off}, {"GONE-01", Severity::Off}};
    f.context.settings.language = "xx"; // no such language
    f.ui.frame(draw);
    f.ui.frame(draw);
    CHECK(open);
    CHECK(f.context.settings.rules.size() == 2);
}
