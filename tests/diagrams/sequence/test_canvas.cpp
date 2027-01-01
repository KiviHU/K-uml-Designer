// The real canvas with a simulated mouse, on a sequence diagram.

#include "canvas/canvas.h"
#include "canvas/canvas_fonts.h"
#include "editor.h"

#include <imgui.h>

#include <filesystem>

using namespace kuml;
using namespace kuml::test;

namespace {

struct Mouse : SequenceEditor {
    Selection selection;
    DiagramColors colors;
    Canvas canvas;
    std::string tool;

    Mouse() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {1000, 800};
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.ConfigInputTrickleEventQueue = false;
        loadCanvasFonts(std::filesystem::path(KUML_ASSETS_DIR) / "fonts");
    }
    ~Mouse() {
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
        setCanvasFonts({});
        ImGui::DestroyContext();
    }
    Mouse(const Mouse&) = delete;
    Mouse& operator=(const Mouse&) = delete;

    void frame() {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({1000, 800});
        ImGui::Begin("test", nullptr, ImGuiWindowFlags_NoDecoration);
        canvas.draw(diagram, {project, stack, selection, type, colors, tool, {}});
        ImGui::End();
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
    void moveTo(Vec2 world) {
        const Vec2 p = canvas.viewport().toScreen(world);
        ImGui::GetIO().AddMousePosEvent(p.x, p.y);
        frame();
    }
    void button(bool down) {
        ImGui::GetIO().AddMouseButtonEvent(0, down);
        frame();
    }
    void grab(Vec2 from, Vec2 to) {
        for (int i = 0; i < 30; ++i) // not a double click
            frame();
        moveTo(from);
        button(true);
        for (int i = 1; i <= 5; ++i)
            moveTo(from + (to - from) * (static_cast<float>(i) / 5.0f));
    }
    void pull(Vec2 from, Vec2 to) {
        grab(from, to);
        button(false);
        checkConsistent();
    }
};

} // namespace

TEST_CASE_FIXTURE(Mouse, "drawing and dragging messages with the mouse") {
    const ViewId a = lifeline(100), b = lifeline(400);
    frame();
    tool = "sequence.async";
    pull({axis(a), 140}, {axis(b), 140});
    pull({axis(b), 200}, {axis(a), 200});
    tool.clear();
    REQUIRE(view().edges.size() == 3); // and the record
    std::vector<ViewId> lines;
    for (const auto& [id, line] : view().edges)
        if (!sequence::isRecord(line))
            lines.push_back(id);
    REQUIRE(lines.size() == 2);
    CHECK(time(lines[0]) < time(lines[1]));

    const Project before = project;
    const float x = axis(a) + 60; // beside the label
    grab({x, height(lines[0])}, {x, height(lines[1]) + 60});
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
    button(false);
    CHECK((project == before));

    pull({x, height(lines[0])}, {x, height(lines[1]) + 60});
    CHECK(time(lines[1]) < time(lines[0]));
    stack.undo(project);
    CHECK((project == before));
}

TEST_CASE_FIXTURE(Mouse, "dragging and resizing a fragment with the mouse") {
    const ViewId a = lifeline(100), b = lifeline(400);
    const ViewId line = connect("async", a, b, 140);
    tool = "sequence.opt";
    frame();
    moveTo({90, 240});
    button(true);
    button(false);
    tool.clear();
    REQUIRE(all(ElementKind::CombinedFragment).size() == 1);
    const ViewId box = viewOf(all(ElementKind::CombinedFragment)[0]);
    const Vec2 tab = bounds(box).min() + Vec2{12, 12};
    pull(tab, {tab.x, 100});
    CHECK(bounds(box).min().y < height(line)); // now it comes first
    CHECK(time(elementOf(box)) < time(line));
}

TEST_CASE_FIXTURE(Mouse, "moving the head of a lifeline down with the mouse") {
    const ViewId a = lifeline(100), b = lifeline(400);
    const ViewId line = connect("async", a, b, 140);
    frame();
    const float top = bounds(b).min().y;
    pull({axis(b), top + 10}, {axis(b), top + 130});
    CHECK(bounds(b).min().y == doctest::Approx(top + 120).epsilon(0.1));
    CHECK(bounds(a).min().y == top);
    CHECK(height(line) > bounds(b).min().y + 32);
}

TEST_CASE_FIXTURE(Mouse, "pulling the lower edge of an execution with the mouse") {
    const ViewId a = lifeline(100), b = lifeline(400);
    const ViewId call = connect("sync", a, b, 140);
    const ViewId reply = replyTo(call);
    const ViewId bar = viewOf(all(K::ExecutionSpecification).at(0));
    frame();
    const Rect old = bounds(bar);
    pull(old.center(), old.center()); // selects it, which shows the handles
    pull({old.center().x, old.max().y}, {old.center().x, old.max().y + 90});
    CHECK(height(reply) == doctest::Approx(old.max().y + 90).epsilon(0.05));
    CHECK(bounds(bar).max().y == doctest::Approx(height(reply)));
    CHECK(bounds(bar).min().y == doctest::Approx(old.min().y));
}

TEST_CASE_FIXTURE(Mouse, "pulling one end of a message to the same lifeline") {
    const ViewId a = lifeline(100), b = lifeline(400);
    const ViewId call = connect("sync", a, a, 140);
    const ViewId reply = replyTo(call);
    frame();
    const Project before = project;
    const float top = height(call), bottom = edge(call).bends.back().y, back = height(reply);
    const float right = axis(a) + 35;
    pull({right, (top + bottom) / 2}, {right, (top + bottom) / 2}); // selects it
    const Vec2 end{axis(a) + 5, bottom};

    grab(end, end + Vec2{0, -20});
    CHECK(edge(call).bends.back().y == doctest::Approx(bottom - 20));
    moveTo({axis(b), bottom}); // over another lifeline it connects instead
    CHECK(edge(call).bends.back().y == bottom);
    moveTo(end + Vec2{0, -20});
    button(false);
    CHECK(height(call) == top);
    CHECK(edge(call).bends.back().y == doctest::Approx(bottom - 20));
    CHECK(height(reply) == back);
    CHECK(edge(call).target == a);
    stack.undo(project);
    CHECK((project == before));
}
