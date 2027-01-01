// The acceptance checks of PLAN.md chapter 9 (1-4, 7, 9 in part, 10), through
// the whole application with simulated mouse and keyboard.

#include "app/application.h"
#include "canvas/canvas_fonts.h"
#include "core/query/query.h"
#include "core/sample.h"
#include "io/files.h"
#include "core/query/uml_text.h"
#include "i18n/translator.h"
#include "ui/document.h"
#include "ui/panels/edit_actions.h"
#include "ui/panels/selecting.h"
#include "ui/panels/commands.h"

#include "headless.h"

#include <doctest/doctest.h>
#include <imgui_internal.h> // ImHashStr, HoveredId

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace kuml;

namespace {

constexpr ImVec2 kScreen{1600, 950};

struct Program {
    Program() {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = kScreen;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        Settings settings;
        settings.language = "en";
        app.emplace(settings, "en");
        frames(4);
        folder = std::filesystem::temp_directory_path() / ("kuml-acceptance-" + std::to_string(std::random_device{}()));
        std::filesystem::create_directories(folder);
    }
    ~Program() {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }

    AppContext& context() { return app->context(); }
    Project& project() { return context().project; }

    // `inside` runs while the frame is open, after the program has drawn.
    void frame(const std::function<void()>& inside = {}) {
        ImGui::NewFrame();
        app->drawFrame();
        if (inside)
            inside();
        ImGui::Render();
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
            texture->SetTexID(1);
            texture->SetStatus(ImTextureStatus_OK);
        }
    }
    void frames(int count = 1) {
        for (int i = 0; i < count; ++i)
            frame();
    }

    // --- Mouse and keyboard ---------------------------------------------------

    void move(ImVec2 to) {
        ImGui::GetIO().AddMousePosEvent(to.x, to.y);
        frame();
    }
    void button(bool down) {
        ImGui::GetIO().AddMouseButtonEvent(0, down);
        frame();
    }
    void rest() { // so that the next click is not a double click
        ImGui::GetIO().DeltaTime = 1.0f;
        frame();
        ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    }
    void click(ImVec2 at) {
        move(at);
        button(true);
        button(false);
        rest();
    }
    void doubleClick(ImVec2 at) {
        move(at);
        for (int i = 0; i < 2; ++i) {
            button(true);
            button(false);
        }
        frames(3);
        rest();
    }
    void drag(ImVec2 from, ImVec2 to) {
        move(from);
        button(true);
        for (int i = 1; i <= 6; ++i) {
            const float t = static_cast<float>(i) / 6.0f;
            move({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t});
        }
        button(false);
        rest();
    }
    void key(ImGuiKeyChord chord) {
        const auto send = [&](bool down) {
            ImGuiIO& io = ImGui::GetIO();
            io.AddKeyEvent(ImGuiMod_Ctrl, down && (chord & ImGuiMod_Ctrl));
            io.AddKeyEvent(ImGuiMod_Shift, down && (chord & ImGuiMod_Shift));
            io.AddKeyEvent(static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_), down);
            frame();
        };
        send(true);
        send(false);
    }
    void write(std::string_view utf8) {
        key(ImGuiMod_Ctrl | ImGuiKey_A);
        key(ImGuiKey_Delete);
        ImGui::GetIO().AddInputCharactersUTF8(std::string(utf8).c_str());
        frames(3);
    }

    // --- Widgets ----------------------------------------------------------------

    static ImGuiWindow* window(std::string_view part) {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->WasActive && !w->Hidden && std::string_view(w->Name).find(part) != std::string_view::npos)
                return w;
        return nullptr;
    }
    // Moves the mouse over the window until it is over the item, then clicks.
    void clickItem(std::string_view in, std::initializer_list<std::string> path) {
        ImGuiWindow* w = window(in);
        CAPTURE(in);
        REQUIRE(w);
        ImGuiID id = w->ID;
        for (const std::string& name : path)
            id = ImHashStr(name.c_str(), 0, id);
        const Rect area{{w->Pos.x, w->Pos.y}, {w->Size.x, w->Size.y}};
        ImGui::SetScrollY(w, 0.0f);
        for (int page = 0; page < 12; ++page) {
            frames(2);
            for (float y = area.min().y + 4; y < std::min(area.max().y, kScreen.y); y += 6)
                for (float x = area.min().x + 14; x < area.max().x; x += 45) {
                    move({x, y});
                    if (ImGui::GetCurrentContext()->HoveredId == id) {
                        click({x, y});
                        return;
                    }
                }
            ImGui::SetScrollY(w, w->Scroll.y + area.size.y * 0.5f);
        }
        const std::string last = *(path.end() - 1);
        FAIL("no item " << last << " in " << w->Name);
    }
    void tool(const std::string& id) {
        clickItem("###toolbox", {"###tool:" + id});
        REQUIRE(context().activeTool == id);
    }

    // --- Canvas -------------------------------------------------------------------

    const Diagram& diagram() { return project().get(context().selection.diagram); }
    Canvas& canvas() { return context().canvases.at(context().selection.diagram); }
    ImVec2 screen(Vec2 world) {
        const ImGuiWindow* w = window("###diagram");
        REQUIRE(w);
        const Rect visible = canvas().visibleArea();
        const float zoom = canvas().viewport().zoom;
        return {w->ContentRegionRect.Max.x - visible.size.x * zoom + (world.x - visible.pos.x) * zoom,
                w->ContentRegionRect.Max.y - visible.size.y * zoom + (world.y - visible.pos.y) * zoom};
    }
    // A point of the visible part of the diagram.
    Vec2 at(float x, float y) { return canvas().visibleArea().pos + Vec2{x, y}; }

    Scene scene() {
        Scene result;
        frame([&] {
            const Diagram& d = diagram();
            result = buildScene(project(), d, *context().diagramTypes.find(d.kind), ImGuiTextMeasurer());
        });
        return result;
    }

    // Zoom 100 %, the content in the upper left corner.
    void resetView() {
        Rect all = diagram().nodes.begin()->second.bounds;
        for (const auto& [id, node] : diagram().nodes)
            all = unite(all, node.bounds);
        canvas().viewport().zoom = 1.0f;
        canvas().viewport().scroll = all.pos - Vec2{40, 40};
        frames(2);
    }
    ViewId newestNode(const Diagram& before) {
        for (const auto& [id, node] : diagram().nodes)
            if (!before.nodes.contains(id) && !node.parent)
                return id;
        for (const auto& [id, node] : diagram().nodes)
            if (!before.nodes.contains(id))
                return id;
        return {};
    }
    ViewId place(const std::string& toolId, Vec2 where) {
        tool(toolId);
        const Diagram before = diagram();
        click(screen(where));
        const ViewId created = newestNode(before);
        REQUIRE(created);
        return created;
    }
    ViewId connect(const std::string& toolId, Vec2 from, Vec2 to) {
        tool(toolId);
        const Diagram before = diagram();
        drag(screen(from), screen(to));
        for (const auto& [id, edge] : diagram().edges)
            if (!before.edges.contains(id))
                return id;
        FAIL("no line was drawn with " << toolId << " from " << screen(from).x << "," << screen(from).y << " to "
             << screen(to).x << "," << screen(to).y << " of " << window("###diagram")->Size.x << "x"
             << window("###diagram")->Size.y << " nodes " << diagram().nodes.size() << " edges " << diagram().edges.size()
             << " tool " << context().activeTool);
        return {};
    }
    Vec2 centre(ViewId node) { return diagram().nodes.at(node).bounds.center(); }
    ElementId elementOf(ViewId view) {
        if (const auto n = diagram().nodes.find(view); n != diagram().nodes.end())
            return n->second.element;
        return diagram().edges.at(view).element;
    }
    // A free place on the line, away from the labels and handles.
    Vec2 onLine(ViewId edge) {
        const Scene s = scene();
        const SceneEdge* line = s.edge(edge);
        REQUIRE(line);
        for (const float t : {0.3f, 0.7f, 0.2f, 0.8f, 0.5f}) {
            const Vec2 p = positionAt(line->route, t).point;
            const bool covered = std::ranges::any_of(s.edges, [&](const SceneEdge& e) {
                return std::ranges::any_of(e.labels, [&](const PlacedLabel& l) { return l.bounds.contains(p); });
            });
            // Away from the corners: there a double click removes the corner.
            const bool corner = std::ranges::any_of(
                line->route, [&](Vec2 q) { return std::hypot(q.x - p.x, q.y - p.y) < 14.0f; });
            if (!covered && !corner)
                return p;
        }
        return positionAt(line->route, 0.4f).point;
    }

    // --- Properties dialog ----------------------------------------------------------

    bool dialogOpen() { return window("###properties_dialog") != nullptr; }
    void openDialog(Vec2 world) {
        doubleClick(screen(world));
        REQUIRE(dialogOpen());
    }
    void field(ElementId element, const char* key_, std::string_view text) {
        clickItem("###properties_dialog/body", {std::to_string(element.value), key_, "##text"});
        write(text);
    }
    void ok() {
        clickItem("###properties_dialog", {"###ok"});
        frames(2);
        REQUIRE_FALSE(dialogOpen());
    }

    // --- The end of every scenario ------------------------------------------------

    // Undo everything, redo it, save, load; then the same through XMI.
    void roundTrips() {
        frames(3);
        const Project made = project();
        while (context().stack.canUndo())
            key(ImGuiMod_Ctrl | ImGuiKey_Z);
        CHECK(project() == start);
        while (context().stack.canRedo())
            key(ImGuiMod_Ctrl | ImGuiKey_Y);
        CHECK(project() == made);

        const std::filesystem::path file = folder / "model.kuml";
        context().projectFile = file;
        key(ImGuiMod_Ctrl | ImGuiKey_S);
        REQUIRE(std::filesystem::exists(file));
        CHECK(projectName(context()).find('*') == std::string::npos);
        setProject(context(), Project::create());
        frames(3);
        REQUIRE(openDocument(context(), file));
        frames(3);
        CHECK(project() == made);

        const std::filesystem::path xmi = folder / "model.xmi";
        REQUIRE(exportDocument(context(), xmi));
        REQUIRE(importDocument(context(), xmi));
        frames(3);
        CHECK(project() == made);
        CHECK(context().report.summary == "");
        CHECK(context().error == "");
        start = project(); // loading started the history anew
    }

    // Starts a diagram with the button of the empty diagram panel.
    void begin(DiagramKind kind) {
        start = project();
        clickItem("###diagram", {"###" + typeName(kind)});
        frames(3);
        REQUIRE(context().selection.diagram);
        REQUIRE(diagram().kind == kind);
    }
    void addDiagram(DiagramKind kind) { // as from the Diagram menu
        frame([&] { createDiagram(context(), kind, {}); });
        frames(4);
    }
    // Drags the first middle handle of the line sideways.
    void bend(ViewId edge) {
        click(screen(onLine(edge)));
        REQUIRE(context().selection.views.contains(edge));
        const Scene s = scene();
        const std::vector<EdgeHandle> handles = visibleHandles(*s.edge(edge), 1.0f / canvas().viewport().zoom);
        const auto middle = std::ranges::find(handles, EdgeHandleKind::Middle, &EdgeHandle::kind);
        REQUIRE(middle != handles.end());
        const Points& route = s.edge(edge)->route;
        const bool flat = route[middle->index].y == route[middle->index + 1].y;
        const Vec2 from = middle->position;
        drag(screen(from), screen(from + (flat ? Vec2{0, 70} : Vec2{70, 0})));
        CHECK_FALSE(diagram().edges.at(edge).bends.empty());
    }
    void moveLabel(ViewId edge) {
        const Scene s = scene();
        REQUIRE_FALSE(s.edge(edge)->labels.empty());
        const Vec2 from = s.edge(edge)->labels.front().bounds.center();
        drag(screen(from), screen(from + Vec2{20, -30}));
        CHECK_FALSE(diagram().edges.at(edge).labels.empty());
    }
    // Double click, type, OK: one undo step.
    void setText(Vec2 where, ViewId view, const char* key_, std::string_view text) {
        openDialog(where);
        field(elementOf(view), key_, text);
        ok();
    }

    test::Headless ui;
    std::optional<Application> app;
    std::filesystem::path folder;
    Project start;
};

} // namespace

TEST_CASE("acceptance: class diagram, linked to a sequence diagram, inheritance and names") {
    Program p;
    p.begin(DiagramKind::Class);
    const ViewId order = p.place("class.class", p.at(60, 60));
    const ViewId customer = p.place("class.class", p.at(460, 60));
    const ElementId orderClass = p.elementOf(order);
    p.openDialog(p.centre(order));
    p.field(orderClass, "properties.name", "Order");
    p.clickItem("###properties_dialog/body",
                {std::to_string(orderClass.value), "properties.operations", "new", "##text"});
    p.write("+ pay() : Boolean");
    p.key(ImGuiKey_Enter);
    p.frames(2);
    p.write("- secret()");
    p.key(ImGuiKey_Enter);
    p.ok();
    REQUIRE(p.project().get(orderClass).name == "Order");
    REQUIRE(p.project().get(orderClass).children.size() == 2);
    const ElementId pay = p.project().get(orderClass).children[0];

    // 4: long names with accents fit on one line after one command.
    p.setText(p.centre(customer), customer, "properties.name", "Ügyfélszolgálati_Árvíztűrő_Tükörfúrógép_Megrendelő");
    {
        const std::string name = p.project().get(p.elementOf(customer)).name;
        float width = 0.0f;
        p.frame([&] { width = ImGuiTextMeasurer().measure(name, FontStyle::Bold).x; });
        CHECK(p.diagram().nodes.at(customer).bounds.size.x >= width);
    }

    // 3: a bent line and a moved label.
    const ViewId association = p.connect("class.association", p.centre(customer), p.centre(order));
    p.setText(p.onLine(association), association, "properties.name", "megrendel");
    p.bend(association);
    p.moveLabel(association);
    p.roundTrips();

    // 2: a second parent is an error until the rule is switched off.
    const DiagramId classes = p.context().selection.diagram;
    p.resetView();
    const Vec2 below = p.diagram().nodes.at(order).bounds.pos + Vec2{40, 360};
    const ViewId first = p.place("class.class", below);
    const ViewId second = p.place("class.class", below + Vec2{300, 0});
    const auto errors = [&](std::string_view rule) {
        p.context().validateNow = true;
        p.frames(2);
        return std::ranges::count_if(p.context().diagnostics, [&](const Diagnostic& d) { return d.ruleId == rule; });
    };
    p.connect("class.generalization", p.centre(order), p.centre(first));
    // While the rule is on, the canvas does not even draw the second one.
    const std::size_t lines = p.diagram().edges.size();
    p.tool("class.generalization");
    p.drag(p.screen(p.centre(order)), p.screen(p.centre(second)));
    CHECK(p.diagram().edges.size() == lines);
    p.key(ImGuiKey_Escape);
    p.context().settings.rules["CLS-01"] = Severity::Off;
    p.connect("class.generalization", p.centre(order), p.centre(second));
    CHECK(errors("CLS-01") == 0);
    p.context().settings.rules.erase("CLS-01");
    CHECK(errors("CLS-01") > 0);

    // 1: from a lifeline of another class only the public operation can be chosen.
    p.addDiagram(DiagramKind::Sequence);
    const DiagramId sequence = p.context().selection.diagram;
    const ViewId left = p.place("sequence.lifeline", p.at(120, 40));
    const ViewId right = p.place("sequence.lifeline", p.at(440, 40));
    const auto setClass = [&](ViewId lifeline, const char* name) {
        const ElementId element = p.elementOf(lifeline);
        p.openDialog(p.diagram().nodes.at(lifeline).bounds.pos + Vec2{40, 15});
        p.clickItem("###properties_dialog/body", {std::to_string(element.value), "properties.class", "##choice"});
        p.frames(2);
        ImGui::GetIO().AddInputCharactersUTF8(name);
        p.frames(3);
        p.key(ImGuiKey_Enter);
        p.ok();
        REQUIRE(lifelineClass(p.project(), element));
    };
    setClass(left, "Ügyfél");
    setClass(right, "Order");
    const float y = p.diagram().nodes.at(left).bounds.pos.y + 130;
    const ViewId message = p.connect("sequence.sync", {p.centre(left).x, y}, {p.centre(right).x, y});
    const ElementId call = p.elementOf(message);
    const ElementId sender = lifelineClass(p.project(), p.elementOf(left));
    CHECK(accessibleOperations(p.project(), sender, orderClass) == std::vector<ElementId>{pay});

    const auto chooseOperation = [&](const char* text) {
        p.openDialog(p.onLine(message));
        p.clickItem("###properties_dialog/body", {std::to_string(call.value), "properties.operation", "##choice"});
        p.frames(2);
        ImGui::GetIO().AddInputCharactersUTF8(text);
        p.frames(3);
        p.key(ImGuiKey_Enter);
        p.frames(2);
    };
    chooseOperation("secret");
    REQUIRE(p.dialogOpen());
    CHECK(Program::window("##Combo") != nullptr);
    p.key(ImGuiKey_Escape); // closes the list, which offers nothing
    p.frames(3);
    CHECK(Program::window("##Combo") == nullptr);
    REQUIRE(p.dialogOpen());
    p.clickItem("###properties_dialog", {"###cancel"});
    p.frames(2);
    CHECK_FALSE(p.project().get(call).as<MessageData>().signature);
    chooseOperation("pay");
    p.ok();
    CHECK(p.project().get(call).as<MessageData>().signature == pay);

    // Renaming the operation shows on the sequence diagram.
    p.context().selection.diagram = classes;
    p.frames(4);
    p.openDialog(p.centre(order));
    p.clickItem("###properties_dialog/body",
                {std::to_string(orderClass.value), "properties.operations", std::to_string(pay.value), "##text"});
    p.write("+ fizet() : Boolean");
    p.key(ImGuiKey_Enter);
    p.ok();
    p.context().selection.diagram = sequence;
    p.frames(4);
    const Scene s = p.scene();
    CHECK(std::ranges::any_of(s.edge(message)->labels,
                              [](const PlacedLabel& l) { return l.text.find("fizet") != std::string::npos; }));
    p.roundTrips();
}

TEST_CASE("acceptance: use case diagram") {
    Program p;
    p.begin(DiagramKind::UseCase);
    const ViewId actor = p.place("usecase.actor", p.at(60, 120));
    const ViewId buy = p.place("usecase.usecase", p.at(420, 60));
    const ViewId pay = p.place("usecase.usecase", p.at(420, 320));
    p.setText(p.centre(buy), buy, "properties.name", "Vásárlás");
    const ViewId association = p.connect("usecase.association", p.centre(actor), p.centre(buy));
    p.setText(p.onLine(association), association, "properties.name", "indítja");
    p.bend(association);
    p.moveLabel(association);
    p.connect("usecase.include", p.centre(buy), p.centre(pay));
    p.roundTrips();
}

TEST_CASE("acceptance: state machine diagram") {
    Program p;
    p.begin(DiagramKind::StateMachine);
    const ViewId idle = p.place("state.state", p.at(60, 80));
    const ViewId busy = p.place("state.state", p.at(480, 280));
    const ViewId initial = p.place("state.initial", p.at(80, 320));
    p.connect("state.transition", p.centre(initial), p.centre(idle));
    const ViewId go = p.connect("state.transition", p.centre(idle), p.centre(busy));
    p.setText(p.onLine(go), go, "properties.guard", "készen áll");
    p.bend(go);
    p.moveLabel(go);
    p.roundTrips();
}

TEST_CASE("acceptance: activity diagram") {
    Program p;
    p.begin(DiagramKind::Activity);
    const ViewId initial = p.place("activity.initial", p.at(60, 80));
    const ViewId action = p.place("activity.action", p.at(240, 60));
    const ViewId decision = p.place("activity.decision", p.at(560, 320));
    p.setText(p.centre(action), action, "properties.name", "Ellenőrzés");
    p.connect("activity.control_flow", p.centre(initial), p.centre(action));
    const ViewId flow = p.connect("activity.control_flow", p.centre(action), p.centre(decision));
    p.setText(p.onLine(flow), flow, "properties.guard", "hibás");
    p.bend(flow);
    p.moveLabel(flow);
    p.roundTrips();
}

TEST_CASE("partitions are added and turned with the buttons of the Properties panel") {
    Program p;
    p.begin(DiagramKind::Activity);
    const ViewId lane = p.place("activity.partition", p.at(40, 40));
    p.tool("activity.fork");
    p.click(p.screen(p.at(100, 150)));
    const auto lanes = [&] {
        std::vector<Rect> result;
        for (const auto& [id, node] : p.diagram().nodes)
            if (p.project().get(node.element).kind == ElementKind::ActivityPartition)
                result.push_back(node.bounds);
        return result;
    };
    const auto press = [&](const std::string& key) {
        selectElement(p.context(), p.diagram().nodes.at(lane).element);
        p.frames(3);
        p.clickItem("###properties", {"###diagram_activity.menu." + key});
        p.frames(3);
    };
    press("add_partition");
    REQUIRE(lanes().size() == 2);
    CHECK(lanes()[1].pos.x == lanes()[0].max().x);
    { // both follow the mouse down
        const std::vector<Rect> old = lanes();
        const Vec2 header = old[1].pos + Vec2{old[1].size.x * 0.5f, 8};
        p.drag(p.screen(header), p.screen(header + Vec2{0, 60}));
        for (std::size_t i = 0; i < 2; ++i)
            CHECK(lanes()[i].pos.y == doctest::Approx(old[i].pos.y + 60).epsilon(0.05));
        CHECK(lanes()[0].pos.y == lanes()[1].pos.y);
    }
    press("left_to_right");
    CHECK(p.diagram().leftToRight);
    CHECK(lanes()[1].pos.y == lanes()[0].max().y);
    press("add_partition_below");
    REQUIRE(lanes().size() == 3);
    CHECK(lanes()[2].pos.y == lanes()[0].max().y);
    p.roundTrips();

    for (const auto& [id, node] : p.diagram().nodes)
        if (p.project().get(node.element).kind == ElementKind::ForkNode) {
            const Vec2 size = node.bounds.size;
            const ViewId fork = id;
            selectElement(p.context(), node.element);
            p.frames(3);
            p.clickItem("###properties", {"###diagram_activity.menu.rotate"});
            p.frames(3);
            CHECK(p.diagram().nodes.at(fork).bounds.size == turned(size));
            break;
        }

    // Without a selection the panel offers what concerns the whole diagram.
    p.context().selection.element = {};
    p.context().selection.views.clear();
    p.frames(3);
    p.clickItem("###properties", {"###diagram_activity.menu.top_to_bottom"});
    p.frames(3);
    CHECK_FALSE(p.diagram().leftToRight);
}

TEST_CASE("acceptance: every text in all three languages, nothing else changes") {
    Program p;
    setProject(p.context(), makeSampleProject());
    p.frames(3);
    const Project before = p.project();
    for (const char* language : {"de", "hu", "en"}) {
        p.context().settings.language = language;
        for (const auto& [id, diagram] : before.diagrams()) {
            p.context().selection.diagram = id;
            p.frames(4);
        }
        CHECK(translator().language() == language);
        CHECK(p.project() == before);
    }
}

TEST_CASE("robustness: a save that fails keeps the old file and the program open") {
    Program p;
    setProject(p.context(), makeSampleProject());
    p.frames(3);
    const std::filesystem::path file = p.folder / "kept.kuml";
    REQUIRE(saveDocument(p.context(), file));
    const std::string before = readFile(file);
    p.addDiagram(DiagramKind::Class); // unsaved changes

    const auto fails = [&] {
        p.context().projectFile = file;
        p.key(ImGuiMod_Ctrl | ImGuiKey_S);
        p.frames(3);
        CHECK_FALSE(p.context().error.empty());
        CHECK(p.context().stack.isModified());
        CHECK(readFile(file) == before);
        p.clickItem("###error", {tr("app.error.close")});
        p.frames(2);
        CHECK(p.context().error.empty());
    };
    std::error_code error;
    // A full disk: the temporary file leads to /dev/full.
    if (std::filesystem::exists("/dev/full")) {
        std::filesystem::create_symlink("/dev/full", p.folder / "kept.kuml.tmp");
        fails();
        CHECK_FALSE(std::filesystem::exists(std::filesystem::symlink_status(p.folder / "kept.kuml.tmp")));
    }
    // A folder that may not be written; root may write anyway.
    std::filesystem::permissions(p.folder, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec,
                                 error);
    if (!error && !std::ofstream(p.folder / "probe"))
        fails();
    std::filesystem::permissions(p.folder, std::filesystem::perms::owner_all, error);

    // Choosing "Save" when the program is closed: it stays open.
    p.context().projectFile = p.folder / "missing" / "model.kuml";
    p.app->requestQuit();
    p.frames(3);
    p.clickItem("###unsaved", {tr("app.unsaved.save")});
    p.frames(3);
    CHECK_FALSE(p.app->wantsQuit());
    CHECK_FALSE(p.context().error.empty());
}

TEST_CASE("robustness: closing with unsaved changes asks, also over other windows") {
    Program p;
    setProject(p.context(), makeSampleProject());
    p.frames(3);
    p.addDiagram(DiagramKind::Class);
    const auto cancel = [&] {
        p.clickItem("###unsaved", {tr("app.unsaved.cancel")});
        p.frames(3);
        CHECK(Program::window("###unsaved") == nullptr);
        CHECK_FALSE(p.app->wantsQuit());
    };

    // While a message is shown: first the message, then the question.
    p.context().error = "something";
    p.frames(3);
    p.app->requestQuit();
    p.frames(3);
    p.clickItem("###error", {tr("app.error.close")});
    p.frames(3);
    CHECK(p.context().error.empty());
    cancel();

    // While the properties dialog is open: it comes back afterwards.
    for (const auto& [id, diagram] : p.project().diagrams())
        if (!diagram.nodes.empty()) {
            p.context().selection.diagram = id;
            p.frames(3);
            p.context().openProperties = diagram.nodes.begin()->first;
            break;
        }
    p.frames(3);
    REQUIRE(p.dialogOpen());
    p.app->requestQuit();
    p.frames(3);
    cancel();
    CHECK(p.dialogOpen());

    p.app->requestQuit();
    p.frames(3);
    p.clickItem("###unsaved", {tr("app.unsaved.discard")});
    CHECK(p.app->wantsQuit());
}

TEST_CASE("an open dialog ends with its program") {
    for (int round = 0; round < 2; ++round) { // most likely at the same address
        Program p;
        setProject(p.context(), makeSampleProject());
        p.frames(3);
        CHECK_FALSE(p.dialogOpen());
        const auto open = [&] {
            p.context().openProperties = p.diagram().nodes.begin()->first;
            p.frames(3);
            REQUIRE(p.dialogOpen());
        };
        open();
        setProject(p.context(), makeSampleProject()); // nor does it edit another project
        p.frames(3);
        CHECK_FALSE(p.dialogOpen());
        open();
    }
}

TEST_CASE("the explorer creates packages with the right button") {
    Program p;
    setProject(p.context(), makeSampleProject());
    p.frames(3);
    const std::size_t before = p.project().elements().size();
    const auto menu = [&](ImVec2 at) {
        p.move(at);
        ImGui::GetIO().AddMouseButtonEvent(1, true);
        p.frame();
        ImGui::GetIO().AddMouseButtonEvent(1, false);
        p.frames(3);
        p.clickItem("##Popup", {std::string("###") + tr("app.menu.package.new")});
        p.frames(2);
    };
    ImGuiWindow* tree = Program::window("explorer/tree");
    REQUIRE(tree);
    menu({tree->Pos.x + 90, tree->Pos.y + 12}); // on the root
    CHECK(p.project().elements().size() == before + 1);
    const ElementId first = p.context().selection.element;
    CHECK(p.project().get(first).kind == ElementKind::Package);
    menu({tree->Pos.x + 90, tree->Pos.y + tree->Size.y - 20}); // below the tree, or on something in it
    CHECK(p.project().elements().size() == before + 2);
}

TEST_CASE("the user chooses which diagrams to import") {
    Program p;
    setProject(p.context(), makeSampleProject());
    p.frames(3);
    const auto file = p.folder / "other.kuml";
    REQUIRE(saveDocument(p.context(), file));
    const std::size_t before = p.project().diagrams().size();
    p.frame([&] { REQUIRE(readForInsertion(p.context(), file)); });
    p.frames(3);
    p.clickItem("###insert", {tr("app.insert.none")});
    CHECK(p.context().insertion->chosen.empty());
    const DiagramId wanted = p.context().insertion->project.diagrams().rbegin()->first;
    p.context().insertion->chosen = {wanted};
    p.clickItem("###insert", {tr("app.insert.accept")});
    p.frames(3);
    CHECK_FALSE(p.context().insertion);
    CHECK(Program::window("###insert") == nullptr);
    CHECK(p.project().diagrams().size() == before + 1);

    // Closing the program while the dialog is open: one question at a time.
    p.frame([&] { REQUIRE(readForInsertion(p.context(), file)); });
    p.frames(3);
    p.app->requestQuit();
    p.frames(3);
    p.clickItem("###unsaved", {tr("app.unsaved.cancel")});
    p.frames(3);
    p.clickItem("###insert", {tr("app.unsaved.cancel")});
    p.frames(3);
    CHECK(p.project().diagrams().size() == before + 1);
}

TEST_CASE("an automatic save is offered when the project is opened again") {
    Program p;
    const auto file = p.folder / "shop.kuml";
    setProject(p.context(), makeSampleProject());
    REQUIRE(saveDocument(p.context(), file));
    p.app->setAutosaveFolder(p.folder / "prefs");
    p.app->openFile(file);
    p.frames(3);
    CHECK(Program::window("###recovery") == nullptr);
    p.addDiagram(DiagramKind::Class);
    const Project latest = p.project();
    ImGui::GetIO().DeltaTime = static_cast<float>(Autosave::kInterval) + 1.0f;
    p.frames(2);
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    REQUIRE(std::filesystem::exists(autosavePath(file)));

    const auto copy = p.folder / "copy.kuml"; // as after a crash
    std::filesystem::copy_file(file, copy);
    std::filesystem::copy_file(autosavePath(file), autosavePath(copy));
    p.app->openFile(copy);
    CHECK_FALSE(std::filesystem::exists(autosavePath(file))); // that project was given up
    p.frames(3);
    p.clickItem("###recovery", {tr("app.recovery.restore")});
    p.frames(3);
    CHECK(p.project() == latest);
    CHECK(p.context().projectFile == copy);
    p.key(ImGuiMod_Ctrl | ImGuiKey_S);
    p.frames(2);
    CHECK_FALSE(p.context().stack.isModified());
    CHECK_FALSE(std::filesystem::exists(autosavePath(copy)));
}

TEST_CASE("robustness: the active diagram disappears while a dialog is open") {
    Program p;
    setProject(p.context(), makeSampleProject());
    p.frames(3);
    const Project sample = p.project();
    for (const auto& [id, diagram] : sample.diagrams()) {
        if (diagram.nodes.empty())
            continue;
        p.context().selection.diagram = id;
        p.frames(3);
        const ViewId view = p.diagram().nodes.begin()->first;
        const ElementId element = p.elementOf(view);
        p.context().openProperties = view;
        p.frames(3);
        REQUIRE(p.dialogOpen());
        p.frame([&] { deleteDiagram(p.context(), id); });
        p.frames(4);
        CHECK_FALSE(p.project().find(id));
        if (p.dialogOpen())
            p.clickItem("###properties_dialog", {"###ok"});
        p.frames(2);
        CHECK_FALSE(p.dialogOpen());

        // And while the question about a deletion is shown.
        p.context().stack.undo(p.context().project);
        p.context().selection.diagram = id;
        p.frames(3);
        p.frame([&] { deleteElement(p.context(), element); });
        p.frames(3);
        p.frame([&] { deleteDiagram(p.context(), id); });
        p.frames(3);
        if (Program::window("###confirm_deletion"))
            p.clickItem("###confirm_deletion", {tr("edit.delete")});
        p.frames(3);
        CHECK(Program::window("###confirm_deletion") == nullptr);
    }
}

TEST_CASE("robustness: damaged files are refused or give a usable model") {
    Program p;
    setProject(p.context(), makeSampleProject());
    p.frames(3);
    const std::filesystem::path kuml = p.folder / "whole.kuml";
    const std::filesystem::path xmi = p.folder / "whole.xmi";
    REQUIRE(saveDocument(p.context(), kuml));
    REQUIRE(exportDocument(p.context(), xmi));

    std::mt19937 random(5);
    const auto pick = [&](std::size_t size) { return static_cast<std::size_t>(random() % size); };
    // Values in quotes, as ids, kinds, names and numbers are in both formats.
    const auto quoted = [](const std::string& text) {
        std::vector<std::pair<std::size_t, std::size_t>> values;
        for (std::size_t from = text.find('"'); from != std::string::npos; from = text.find('"', from + 1)) {
            const std::size_t to = text.find('"', from + 1);
            if (to == std::string::npos)
                break;
            values.emplace_back(from + 1, to - from - 1);
            from = to;
        }
        return values;
    };
    const auto damage = [&](std::string text) {
        const auto values = quoted(text);
        switch (pick(5)) {
        case 0: text.resize(pick(text.size())); break;
        case 1: text[pick(text.size())] = static_cast<char>(random()); break;
        case 2: { // a piece is missing
            const std::size_t at = pick(text.size());
            text.erase(at, 1 + pick(200));
            break;
        }
        case 3: { // some references point to the wrong thing
            for (int i = 0; i < 3 && !values.empty(); ++i) {
                const auto [from, length] = values[pick(values.size())];
                const auto now = quoted(text);
                const auto [to, size] = now[pick(now.size())];
                if (from + length < text.size())
                    text.replace(to, size, std::string(text.substr(from, length)));
            }
            break;
        }
        default: {
            const char* const odd[] = {"", "0", "-1", "1e39", "99999999999999999999", "null", "Class", "\xff"};
            if (!values.empty()) {
                const auto [from, length] = values[pick(values.size())];
                text.replace(from, length, odd[pick(8)]);
            }
        }
        }
        return text;
    };

    int loaded = 0;
    for (const auto& [whole, isXmi] : {std::pair{kuml, false}, std::pair{xmi, true}}) {
        const std::string good = readFile(whole);
        for (int round = 0; round < 250; ++round) {
            CAPTURE(isXmi);
            CAPTURE(round);
            const std::filesystem::path file = p.folder / (isXmi ? "damaged.xmi" : "damaged.kuml");
            writeFile(file, damage(good));
            const Project before = p.project();
            const bool opened = isXmi ? importDocument(p.context(), file) : openDocument(p.context(), file);
            if (!opened) {
                CHECK_FALSE(p.context().error.empty());
                CHECK(p.project() == before);
            } else {
                ++loaded;
                p.context().validateNow = true;
                std::vector<DiagramId> diagrams;
                for (const auto& [id, diagram] : p.project().diagrams())
                    diagrams.push_back(id);
                for (const DiagramId id : diagrams) {
                    p.context().selection.diagram = id;
                    p.frames(2);
                }
            }
            p.context().error.clear();
            p.context().errorDetail.clear();
            p.context().report = {};
            p.frames(1);
        }
    }
    CHECK(loaded > 0);
}
