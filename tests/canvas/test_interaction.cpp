// Drives the canvas with simulated mouse input, without a window.

#include "../../tools/canvas_demo/demo_diagram_type.h"
#include "canvas/canvas.h"
#include "canvas/canvas_fonts.h"
#include "canvas/imgui_painter.h"
#include "canvas/reconnect.h"
#include "canvas/scene.h"
#include "core/sample.h"

#include <doctest/doctest.h>
#include <imgui.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <ostream>

namespace kuml {
static std::ostream& operator<<(std::ostream& out, Vec2 v) { return out << "(" << v.x << ", " << v.y << ")"; }
} // namespace kuml

using namespace kuml;

namespace {

struct ImGuiSession {
    ImGuiSession() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {1000, 700};
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        // Events of one frame apply together, so that a frame is one step here.
        io.ConfigInputTrickleEventQueue = false;
        loadCanvasFonts(std::filesystem::path(KUML_ASSETS_DIR) / "fonts");
    }
    ~ImGuiSession() {
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
        setCanvasFonts({});
        ImGui::DestroyContext();
    }
    ImGuiSession(const ImGuiSession&) = delete;
    ImGuiSession& operator=(const ImGuiSession&) = delete;

    static void render() {
        ImGui::Render();
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
            if (texture->Status == ImTextureStatus_WantCreate)
                texture->SetTexID(1);
            if (texture->Status == ImTextureStatus_WantDestroy) {
                texture->SetTexID(ImTextureID_Invalid);
                texture->SetStatus(ImTextureStatus_Destroyed);
            } else {
                texture->SetStatus(ImTextureStatus_OK);
            }
        }
    }
};

// The class diagram of the sample: Customer (60, 60, 160 x 80), Order (380, 160,
// 240 x 120) and an association with the bends (300, 100) and (300, 220).
struct Fixture {
    ImGuiSession imgui;
    Project project = makeSampleProject();
    CommandStack stack;
    Selection selection;
    DemoDiagramType type;
    DiagramColors colors;
    Canvas canvas;
    std::string tool;
    CanvasEvents events;
    DiagramId diagram = project.diagrams().begin()->first;
    ViewId customer = nodeOf("Customer");
    ViewId order = nodeOf("Order");
    ViewId places = view().edges.begin()->first;
    Project original = project;

    Fixture() { frame(); }

    const Diagram& view() const { return project.get(diagram); }
    const EdgeView& edge() const { return view().edges.at(places); }
    const Rect& bounds(ViewId id) const { return view().nodes.at(id).bounds; }
    ViewId nodeOf(const std::string& name) const {
        for (const auto& [id, node] : view().nodes)
            if (project.get(node.element).name == name)
                return id;
        return {};
    }

    void frame() {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({1000, 700});
        ImGui::Begin("test", nullptr, ImGuiWindowFlags_NoDecoration);
        const CanvasEvents e = canvas.draw(diagram, {project, stack, selection, type, colors, tool});
        if (e.doubleClicked)
            events.doubleClicked = e.doubleClicked;
        events.toolFinished |= e.toolFinished;
        ImGui::End();
        ImGuiSession::render();
    }

    // All positions are world coordinates.
    void moveTo(Vec2 world) {
        const Vec2 p = canvas.viewport().toScreen(world);
        ImGui::GetIO().AddMousePosEvent(p.x, p.y);
        frame();
    }
    void button(bool down, int which = 0) {
        ImGui::GetIO().AddMouseButtonEvent(which, down);
        frame();
    }
    void key(ImGuiKey k, bool down) {
        ImGui::GetIO().AddKeyEvent(k, down);
        frame();
    }
    // Long enough for the next click not to become a double click.
    void pause() {
        for (int i = 0; i < 30; ++i)
            frame();
    }
    void click(Vec2 at) {
        moveTo(at);
        button(true);
        button(false);
        pause();
    }
    void doubleClick(Vec2 at) {
        moveTo(at);
        for (int i = 0; i < 2; ++i) {
            button(true);
            button(false);
        }
        pause();
    }
    void grab(Vec2 from, Vec2 to) {
        moveTo(from);
        button(true);
        for (int i = 1; i <= 5; ++i)
            moveTo(from + (to - from) * (static_cast<float>(i) / 5.0f));
    }
    void drag(Vec2 from, Vec2 to) {
        grab(from, to);
        button(false);
        pause();
    }
    void selectLine() {
        click({300, 190}); // beside the middle handle and the labels
        REQUIRE(selection.views == std::set{places});
    }
    void undoRestoresTheOriginal() {
        REQUIRE(stack.canUndo());
        stack.undo(project);
        CHECK(project == original);
        CHECK_FALSE(stack.canUndo()); // the whole drag was one step
        frame();
    }
};

} // namespace

TEST_CASE_FIXTURE(Fixture, "clicking selects and changes nothing") {
    click({100, 100});
    CHECK(selection.diagram == diagram);
    CHECK(selection.views == std::set{customer});
    CHECK(project.get(selection.element).name == "Customer");
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    click({450, 200});
    CHECK(selection.views == std::set{customer, order});
    click({450, 200});
    CHECK(selection.views == std::set{customer});
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    click({700, 500});
    CHECK(selection.views.empty());
    CHECK_FALSE(selection.element);
    CHECK(project == original);
    CHECK_FALSE(stack.canUndo());
}

TEST_CASE_FIXTURE(Fixture, "dragging a node moves it on the grid and the line follows") {
    drag({100, 100}, {123, 311});
    CHECK(bounds(customer).pos == Vec2{80, 270});
    CHECK(edge().bends.front().y >= 270); // the corner came along
    stack.undo(project);
    CHECK(project == original);
    CHECK_FALSE(stack.canUndo());
    stack.redo(project);
    CHECK(bounds(customer).pos == Vec2{80, 270});
}

TEST_CASE_FIXTURE(Fixture, "Alt switches snapping off") {
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, true);
    drag({100, 100}, {123, 111});
    CHECK(bounds(customer).pos.x == doctest::Approx(83));
    CHECK(bounds(customer).pos.y == doctest::Approx(71));
}

TEST_CASE_FIXTURE(Fixture, "two drags are two undo steps") {
    drag({100, 100}, {150, 100});
    drag({150, 100}, {200, 100});
    CHECK(bounds(customer).pos.x == 160);
    stack.undo(project);
    CHECK(bounds(customer).pos.x == 110);
    stack.undo(project);
    CHECK(project == original);
}

TEST_CASE_FIXTURE(Fixture, "dragging back to the start leaves no undo step") {
    grab({100, 100}, {200, 200});
    moveTo({100, 100});
    button(false);
    CHECK(project == original);
    CHECK_FALSE(stack.canUndo());
}

TEST_CASE_FIXTURE(Fixture, "Escape cancels a drag") {
    grab({100, 100}, {200, 200});
    CHECK_FALSE(project == original);
    key(ImGuiKey_Escape, true);
    key(ImGuiKey_Escape, false);
    CHECK(project == original);
    CHECK_FALSE(stack.canUndo());
    moveTo({300, 300}); // still pressed, but nothing is dragged any more
    button(false);
    CHECK(project == original);
}

TEST_CASE_FIXTURE(Fixture, "an undo during a drag ends the drag") {
    grab({100, 100}, {200, 200});
    stack.undo(project);
    moveTo({250, 250});
    button(false);
    CHECK(project == original);
}

TEST_CASE_FIXTURE(Fixture, "dragging a corner") {
    selectLine();
    drag({300, 100}, {260, 120});
    CHECK(edge().bends == std::vector<Vec2>{{260, 120}, {260, 220}});
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "dragging the middle handle shifts the segment sideways") {
    selectLine();
    drag({300, 160}, {250, 175});
    CHECK(edge().bends == std::vector<Vec2>{{250, 100}, {250, 220}});
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "in Free style the middle handle inserts a corner") {
    {
        Transaction tx(project);
        tx.edit(diagram).edges.at(places).style = RouteStyle::Free;
        tx.commit(stack, "edit.create");
    }
    stack.clear();
    original = project;
    selectLine();
    drag({300, 160}, {250, 170});
    CHECK(edge().bends == std::vector<Vec2>{{300, 100}, {250, 170}, {300, 220}});
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "a double click removes a corner") {
    selectLine();
    doubleClick({300, 100});
    CHECK(edge().bends.size() == 1);
    CHECK_FALSE(events.doubleClicked);
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "a double click elsewhere is reported") {
    doubleClick({450, 200});
    CHECK(events.doubleClicked == order);
    CHECK(project == original);
}

TEST_CASE_FIXTURE(Fixture, "dragging a label") {
    // Its stored position: 95% along the line, 18 above it.
    const Vec2 center = positionAt({{220, 100}, {300, 100}, {300, 220}, {380, 220}}, 0.95f).point + Vec2{-10, -18};
    drag(center, center + Vec2{15, -60});
    CHECK(selection.views == std::set{places});
    REQUIRE(edge().labels.size() == 1);
    CHECK(edge().labels[0].role == LabelRole::TargetMultiplicity);
    CHECK(edge().labels[0].anchorT == 1.0f);
    const Vec2 now = Vec2{380, 220} + edge().labels[0].offset;
    CHECK(now.x == doctest::Approx(center.x + 15));
    CHECK(now.y == doctest::Approx(center.y - 60));
    CHECK(edge().bends == original.get(diagram).edges.at(places).bends);
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "a label moved from its default position is stored") {
    const ImVec2 size = ImGui::GetIO().Fonts->Fonts[0]->CalcTextSizeA(kCanvasFontSize, 1000, 0, "places");
    const Vec2 center{300 + 5 + size.x * 0.5f, 160}; // right of the vertical segment
    drag(center, center + Vec2{20, 0});
    REQUIRE(edge().labels.size() == 2);
    CHECK(edge().labels[1].role == LabelRole::Name);
    CHECK(edge().labels[1].offset.x == doctest::Approx(25 + size.x * 0.5f));
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "the context menu resets labels") {
    selectLine();
    REQUIRE(edge().labels.size() == 1);
    moveTo({300, 190});
    button(true, 1);
    button(false, 1);
    frame();
    // The entry "reset all" is the first one, just beside the mouse.
    const Vec2 entry = canvas.viewport().toWorld(canvas.viewport().toScreen({300, 190}) + Vec2{20, 16});
    click(entry);
    CHECK(edge().labels.empty());
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "a selection frame selects what it encloses") {
    drag({700, 400}, {40, 40});
    CHECK(selection.views == std::set{customer, order, places});
    SUBCASE("and dragging one moves all, including the corners") {
        drag({100, 100}, {110, 130});
        CHECK(bounds(customer).pos == Vec2{70, 90});
        CHECK(bounds(order).pos == Vec2{390, 190});
        CHECK(edge().bends == std::vector<Vec2>{{310, 130}, {310, 250}});
        undoRestoresTheOriginal();
    }
    SUBCASE("a click selects only one again") {
        click({450, 200});
        CHECK(selection.views == std::set{order});
    }
}

TEST_CASE_FIXTURE(Fixture, "resizing") {
    click({100, 100});
    drag({220, 140}, {251, 168});
    CHECK(bounds(customer) == Rect{{60, 60}, {190, 110}});
    CHECK_FALSE(view().nodes.at(customer).autoSize);
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "tools create nodes, nested nodes and lines") {
    tool = "demo.package";
    click({102, 401});
    CHECK(events.toolFinished);
    const ViewId package = *selection.views.begin();
    CHECK(bounds(package).pos == Vec2{100, 400});

    tool = "demo.class";
    click({150, 480}); // below the header
    const ViewId inner = *selection.views.begin();
    CHECK(view().nodes.at(inner).parent == package);

    // The child moves with its parent.
    tool.clear();
    drag({110, 550}, {160, 550});
    CHECK(bounds(package).pos == Vec2{150, 400});
    CHECK(bounds(inner).pos == Vec2{200, 480});

    events = {};
    tool = "demo.generalization";
    drag({250, 500}, {400, 250});
    CHECK(events.toolFinished);
    const EdgeView created = view().edges.at(*selection.views.begin());
    CHECK(created.source == inner);
    CHECK(created.target == order);

    // canConnect allows only one superclass and never a package.
    events = {};
    const std::size_t count = view().edges.size();
    drag({250, 500}, {100, 100});
    drag({100, 100}, {160, 550});
    CHECK(view().edges.size() == count);
    CHECK_FALSE(events.toolFinished);
}

TEST_CASE_FIXTURE(Fixture, "a line can be drawn with two clicks, also to the same node") {
    tool = "demo.association";
    click({100, 100});
    CHECK(view().edges.size() == 1);
    click({450, 200});
    CHECK(view().edges.size() == 2);
    undoRestoresTheOriginal();
    click({100, 100});
    click({120, 110});
    REQUIRE(view().edges.size() == 2);
    const EdgeView& loop = view().edges.rbegin()->second;
    CHECK(loop.source == customer);
    CHECK(loop.target == customer);
}

TEST_CASE_FIXTURE(Fixture, "a line end can be moved to another node") {
    tool = "demo.class";
    click({400, 400});
    const ViewId other = *selection.views.begin();
    tool.clear();
    stack.clear();
    original = project;

    selectLine();
    drag({380, 220}, {450, 430});
    CHECK(edge().target == other);
    const auto& ends = project.get(edge().element).as<AssociationData>().memberEnds;
    CHECK(project.get(ends[1]).as<PropertyData>().type == view().nodes.at(other).element);
    undoRestoresTheOriginal();

    SUBCASE("but not to empty space") {
        drag({380, 220}, {700, 500});
        CHECK(project == original);
    }
    SUBCASE("and not where the tool would refuse it") {
        tool = "demo.package";
        click({700, 400});
        tool.clear();
        selectLine();
        drag({380, 220}, {800, 500});
        CHECK(edge().target == order);
    }
}

TEST_CASE_FIXTURE(Fixture, "a generalization can move although a class may have only one") {
    tool = "demo.generalization";
    drag({100, 100}, {450, 200});
    const ViewId line = *selection.views.begin();
    tool = "demo.class";
    click({60, 400});
    const ViewId other = *selection.views.begin();
    const Project before = project;
    CHECK(canReconnect(project, type, diagram, line, EdgeSide::Target, other));
    CHECK_FALSE(canReconnect(project, type, diagram, line, EdgeSide::Target, customer)); // itself
    CHECK(project == before);

    // The generalization is owned by its source and moves with it.
    Transaction tx(project);
    REQUIRE(reconnect(tx, diagram, line, EdgeSide::Source, other));
    const Element& element = project.get(view().edges.at(line).element);
    CHECK(element.owner == view().nodes.at(other).element);
    CHECK(element.as<RelationshipData>().source == view().nodes.at(other).element);
}

TEST_CASE_FIXTURE(Fixture, "messages move up and down") {
    for (const auto& [id, d] : project.diagrams())
        if (d.kind == DiagramKind::Sequence)
            diagram = id;
    type = DemoDiagramType(DiagramKind::Sequence);
    places = view().edges.begin()->first;
    frame();
    drag({200, 100}, {210, 163});
    REQUIRE(edge().bends.size() == 1);
    CHECK(edge().bends[0].y == 160);
    undoRestoresTheOriginal();
}

TEST_CASE_FIXTURE(Fixture, "the wheel zooms around the mouse and the middle button pans") {
    moveTo({450, 200});
    const Vec2 screen = canvas.viewport().toScreen({450, 200});
    ImGui::GetIO().AddMouseWheelEvent(0, 3);
    frame();
    CHECK(canvas.viewport().zoom == doctest::Approx(1.331));
    CHECK(canvas.viewport().toWorld(screen).x == doctest::Approx(450));
    CHECK(canvas.viewport().toWorld(screen).y == doctest::Approx(200));

    button(true, 2);
    ImGui::GetIO().AddMousePosEvent(screen.x + 100, screen.y + 50);
    frame();
    button(false, 2);
    CHECK(canvas.viewport().toScreen({450, 200}).x == doctest::Approx(screen.x + 100));

    canvas.zoomToFit();
    frame();
    const Vec2 low = canvas.viewport().toScreen({60, 60});
    const Vec2 high = canvas.viewport().toScreen({620, 280});
    CHECK(canvas.viewport().zoom == 1.0f);
    CHECK(low.x + high.x == doctest::Approx(1000));
    CHECK(project == original);
}

TEST_CASE_FIXTURE(Fixture, "dragging works at any zoom") {
    canvas.viewport().zoom = 0.5f;
    canvas.viewport().scroll = {-50, -30};
    drag({100, 100}, {200, 150});
    CHECK(bounds(customer).pos == Vec2{160, 110});
}

TEST_CASE_FIXTURE(Fixture, "stale ids in the selection are harmless") {
    selection.diagram = diagram;
    selection.views = {ViewId{9999}, customer};
    drag({100, 100}, {150, 100});
    CHECK(bounds(customer).pos.x == 110);
}

TEST_CASE_FIXTURE(Fixture, "text is measured independently of zoom and current font") {
    ImGui::NewFrame();
    const ImGuiTextMeasurer measurer;
    const Vec2 normal = measurer.measure("Árvíztűrő", FontStyle::Regular);
    CHECK(normal.y == kCanvasFontSize);
    CHECK(measurer.measure("Árvíztűrő", FontStyle::Bold).x > normal.x);
    ImGui::PushFont(nullptr, 40.0f);
    CHECK(measurer.measure("Árvíztűrő", FontStyle::Regular) == normal);
    ImGui::PopFont();
    // Without the other fonts everything falls back to the regular one.
    setCanvasFonts({canvasFont(FontStyle::Regular), nullptr, nullptr, nullptr});
    CHECK(measurer.measure("Árvíztűrő", FontStyle::BoldItalic) == normal);
    ImGui::EndFrame();
}

namespace {

// Uses every hook that the demo type leaves at its default.
class HookedType : public DemoDiagramType {
public:
    std::vector<Tool> tools() const override {
        std::vector<Tool> tools = DemoDiagramType::tools();
        for (Tool& tool : tools)
            tool.looseEnds = tool.id == "demo.association";
        return tools;
    }
    bool canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const override {
        CHECK((request.source || request.target));
        return (!request.source || !request.target) || DemoDiagramType::canConnect(project, diagram, request);
    }
    ViewId createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const override {
        last = request;
        if (request.source && request.target)
            return DemoDiagramType::createEdge(tx, diagram, request);
        return tx.addEdge(diagram, {}, request.source, request.target).id;
    }
    bool reparent(Transaction& tx, DiagramId diagram, ViewId node, ViewId parent) const override {
        const auto& nodes = tx.project().get(diagram).nodes;
        tx.move(nodes.at(node).element, parent ? nodes.at(parent).element : tx.project().root());
        tx.edit(diagram).nodes.at(node).parent = parent;
        return true;
    }
    ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element, Vec2 position) const override {
        return tx.addNode(diagram, element, {position, {100, 60}}).id;
    }
    mutable EdgeRequest last;
};

struct HookFixture : Fixture {
    HookedType hooked;
    void hookedFrame(const std::function<void()>& before = {}) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({1000, 700});
        ImGui::Begin("test", nullptr, ImGuiWindowFlags_NoDecoration);
        if (before)
            before();
        canvas.draw(diagram, {project, stack, selection, hooked, colors, tool});
        ImGui::End();
        ImGuiSession::render();
    }
    void mouse(Vec2 world) {
        const Vec2 p = canvas.viewport().toScreen(world);
        ImGui::GetIO().AddMousePosEvent(p.x, p.y);
        hookedFrame();
    }
    void press(bool down) {
        ImGui::GetIO().AddMouseButtonEvent(0, down);
        hookedFrame();
    }
    void hookedDrag(Vec2 from, Vec2 to) {
        mouse(from);
        press(true);
        mouse((from + to) * 0.5f);
        mouse(to);
        press(false);
    }
};

} // namespace

TEST_CASE_FIXTURE(HookFixture, "a tool with loose ends may start or end at an empty place") {
    tool = "demo.association";
    const std::size_t count = view().edges.size();
    SUBCASE("lost") {
        hookedDrag({100, 100}, {120, 500});
        CHECK(hooked.last.source == customer);
        CHECK_FALSE(hooked.last.target);
    }
    SUBCASE("found") {
        hookedDrag({120, 500}, {100, 100});
        CHECK_FALSE(hooked.last.source);
        CHECK(hooked.last.target == customer);
        CHECK(hooked.last.from.y == doctest::Approx(500));
        CHECK(hooked.last.to.y == doctest::Approx(100));
    }
    CHECK(view().edges.size() == count + 1);
}

TEST_CASE_FIXTURE(HookFixture, "a line never has two loose ends") {
    tool = "demo.association";
    hookedDrag({120, 500}, {300, 560});
    CHECK(project == original);
}

TEST_CASE_FIXTURE(HookFixture, "a node dropped into a container changes its parent in the same undo step") {
    tool = "demo.package";
    mouse({60, 400});
    press(true);
    press(false);
    tool.clear();
    const ViewId package = *selection.views.begin();
    REQUIRE(package != customer);
    const Project before = project;
    const Vec2 inside = bounds(package).center();
    hookedDrag({100, 100}, inside);
    CHECK(view().nodes.at(customer).parent == package);
    CHECK(project.get(view().nodes.at(customer).element).owner == view().nodes.at(package).element);
    stack.undo(project);
    CHECK(project == before);
}

TEST_CASE_FIXTURE(HookFixture, "an element dragged from elsewhere appears where it is dropped") {
    const ElementId element = view().nodes.at(customer).element;
    const std::size_t count = view().nodes.size();
    const auto source = [&] {
        ImGui::SetCursorScreenPos({5, 5});
        ImGui::Button("source", {40, 20});
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload(kElementPayload, &element, sizeof element);
            ImGui::EndDragDropSource();
        }
    };
    const auto step = [&](float x, float y) {
        ImGui::GetIO().AddMousePosEvent(x, y);
        hookedFrame(source);
        hookedFrame(source);
    };
    step(20, 15);
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    step(20, 15);
    step(100, 300);
    step(400, 500);
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    step(400, 500);
    REQUIRE(view().nodes.size() == count + 1);
    const ViewId created = *selection.views.begin();
    CHECK(view().nodes.at(created).element == element);
    CHECK(std::abs(bounds(created).pos.y - canvas.viewport().toWorld({400, 500}).y) <= 5.0f);
    stack.undo(project);
    CHECK(project == original);
}

TEST_CASE_FIXTURE(Fixture, "reveal moves the view only when needed") {
    const Vec2 start = canvas.viewport().scroll;
    canvas.reveal({customer});
    frame();
    CHECK(canvas.viewport().scroll == start);
    canvas.viewport().scroll = {5000, 5000};
    canvas.reveal({customer});
    frame();
    CHECK(canvas.visibleArea().contains(bounds(customer).center()));
}

// Task S: 500 nodes and 800 lines must stay usable while dragging.
TEST_CASE_FIXTURE(Fixture, "dragging in a large diagram is fast") {
    constexpr int kColumns = 25;
    constexpr int kRows = 20;
    std::vector<ViewId> nodes;
    {
        Transaction tx(project);
        Diagram& d = tx.edit(diagram);
        d.nodes.clear();
        d.edges.clear();
        std::vector<ElementId> elements;
        for (int i = 0; i < kColumns * kRows; ++i) {
            elements.push_back(tx.create(ElementKind::Class, project.root(), "Class").id);
            const Vec2 at{static_cast<float>(i % kColumns) * 200, static_cast<float>(i / kColumns) * 140};
            nodes.push_back(tx.addNode(diagram, elements.back(), {at, {120, 60}}).id);
        }
        // Mostly neighbours, as in a tidy diagram; every tenth line goes far.
        for (int i = 0; i < 800; ++i) {
            const auto a = static_cast<std::size_t>(i * 7 % (kColumns * kRows));
            const std::size_t steps[] = {1, kColumns, kColumns + 1, kColumns - 1, 2};
            const std::size_t step = i % 10 == 0 ? 3 * kColumns + 4 : steps[static_cast<std::size_t>(i) % 5];
            const std::size_t b = (a + step) % nodes.size();
            Element& line = tx.create(ElementKind::Dependency, elements[a]);
            line.as<RelationshipData>() = {elements[a], elements[b]};
            tx.addEdge(diagram, line.id, nodes[a], nodes[b]);
        }
        tx.commit(stack, "test");
    }
    using Clock = std::chrono::steady_clock;
    const auto milliseconds = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    Clock::time_point start = Clock::now();
    frame(); // routes everything
    MESSAGE("first frame: ", milliseconds(Clock::now() - start), " ms");

    const Vec2 from = bounds(nodes[5 * kColumns + 3]).center();
    moveTo(from);
    button(true);
    buildScene(project, view(), type, ImGuiTextMeasurer()); // the overview is already open
    double total = 0;
    double worst = 0;
    constexpr int kFrames = 100;
    for (int i = 1; i <= kFrames; ++i) {
        start = Clock::now();
        moveTo(from + Vec2{static_cast<float>(i) * 3, static_cast<float>(i)});
        buildScene(project, view(), type, ImGuiTextMeasurer()); // as the overview does
        const double took = milliseconds(Clock::now() - start);
        total += took;
        worst = std::max(worst, took);
    }
    button(false);
    MESSAGE("dragging: ", total / kFrames, " ms per frame on average, ", worst, " ms at worst");
#ifdef NDEBUG
    CHECK(total / kFrames < 16.0);
#endif
}
