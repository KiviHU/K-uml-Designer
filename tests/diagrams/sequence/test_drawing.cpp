#include "../recording_painter.h"
#include "core/sample.h"
#include "editor.h"
#include "i18n/translator.h"

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

RecordingPainter paint(const SequenceEditor& e, ViewId id) {
    RecordingPainter painter;
    e.type.drawNode(painter, e.project, e.view(), e.view().nodes.at(id));
    return painter;
}

bool shows(const RecordingPainter& painter, const std::string& text) {
    return std::any_of(painter.texts.begin(), painter.texts.end(), [&](const auto& t) { return t.text == text; });
}

} // namespace

TEST_CASE_FIXTURE(SequenceEditor, "the notation of the nodes") {
    const ViewId a = lifeline(100, cls("Order")), b = lifeline(300);
    const std::string head = project.get(elementOf(a)).name + " : Order";
    CHECK(shows(paint(*this, a), head));
    CHECK(paint(*this, a).lines.size() == 1);

    const ViewId loop = node("loop", {90, 140});
    change([&](Transaction& tx) {
        const ElementId operand = sequence::operandsOf(tx.project(), elementOf(loop)).front();
        tx.edit(operand).as<OperandData>().guard = "more";
        return true;
    });
    CHECK(shows(paint(*this, loop), "loop"));
    CHECK(shows(paint(*this, viewOf(sequence::operandsOf(project, elementOf(loop)).front())), "[more]"));

    const ViewId use = node("use", {90, bounds(loop).max().y + 60});
    CHECK(shows(paint(*this, use), "ref"));
    CHECK(paint(*this, a).lines.size() == 2); // interrupted by the interaction use

    const ViewId cross = node("destruction", {axis(b), bounds(use).max().y + 60});
    CHECK(paint(*this, cross).lines.size() == 2);
}

TEST_CASE_FIXTURE(SequenceEditor, "the notation of the messages") {
    const ViewId a = lifeline(100), b = lifeline(300), c = lifeline(500);
    const auto look = [&](ViewId id) { return type.edgeAppearance(project, edge(id)); };
    const ViewId sync = connect("sync", a, b, 140);
    CHECK(look(sync).target == EdgeEnd::FilledArrow);
    CHECK_FALSE(look(sync).dashed);
    CHECK(look(replyTo(sync)).dashed);
    const ViewId async = connect("async", a, b, 260);
    CHECK(look(async).target == EdgeEnd::OpenArrow);
    CHECK_FALSE(look(async).dashed);
    CHECK(look(connect("create", a, c, 330)).dashed);

    const auto route = type.fixedRoute(project, view(), edge(sync));
    REQUIRE(route);
    CHECK(route->front().y == route->back().y);
    CHECK(route->front().x == doctest::Approx(axis(a)));
    CHECK(route->back().x == doctest::Approx(axis(b) - 5)); // at the execution
}

TEST_CASE("the sample can be drawn before it is tidied") {
    const Project project = makeSampleProject();
    const sequence::SequenceDiagramType type;
    int messages = 0;
    for (const auto& [id, diagram] : project.diagrams())
        if (diagram.kind == DiagramKind::Sequence)
            for (const auto& [view, edge] : diagram.edges) {
                const auto route = type.fixedRoute(project, diagram, edge);
                REQUIRE(route);
                CHECK(route->front().y > 72);
                ++messages;
            }
    CHECK(messages > 0);
}

TEST_CASE_FIXTURE(SequenceEditor, "all texts exist") {
    translator().load(std::filesystem::path(KUML_ASSETS_DIR) / "lang");
    for (const Tool& tool : type.tools())
        CHECK(tr(tool.labelKey) != tool.labelKey);
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId call = connect("sync", a, b, 140);
    const ViewId alt = node("alt", {90, 260});
    for (const ViewId id : {a, call, alt, viewOf(sequence::operandsOf(project, elementOf(alt)).front())})
        for (const MenuAction& action : type.menuActions(project, view(), id))
            CHECK(tr(action.labelKey) != action.labelKey);
}
