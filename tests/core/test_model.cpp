#include "core/project.h"
#include "core/sample.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <stdexcept>

using namespace kuml;

TEST_CASE("kind names can be read back") {
    for (int i = 0; i <= static_cast<int>(ElementKind::InteractionUse); ++i) {
        const auto kind = static_cast<ElementKind>(i);
        CHECK(kindFromName(kindName(kind)) == kind);
    }
    CHECK_FALSE(kindFromName("Nonsense"));
}

TEST_CASE("the sample project is consistent and links all diagrams") {
    const Project project = makeSampleProject();
    CHECK(project.diagrams().size() == 5);
    CHECK(Project::assemble(project.root(), project.elements(), project.diagrams()) == project);

    for (const auto& [id, diagram] : project.diagrams()) {
        CHECK(project.find(diagram.context));
        for (const auto& [viewId, node] : diagram.nodes)
            CHECK(project.find(node.element));
        for (const auto& [viewId, edge] : diagram.edges) {
            CHECK(project.find(edge.element));
            CHECK(diagram.nodes.contains(edge.source));
            CHECK(diagram.nodes.contains(edge.target));
        }
    }

    // The message calls an operation owned by the class behind its receiver.
    const auto message = std::ranges::find_if(project.elements(), [](const auto& entry) {
        return entry.second.kind == ElementKind::Message;
    });
    REQUIRE(message != project.elements().end());
    const auto& data = message->second.as<MessageData>();
    const ElementId lifeline = project.get(data.receiveEvent).as<OccurrenceData>().covered;
    const ElementId part = project.get(lifeline).as<LifelineData>().represents;
    CHECK(project.get(data.signature).owner == project.get(part).as<PropertyData>().type);
}

TEST_CASE("inconsistent data is rejected") {
    const Project project = makeSampleProject();
    auto elements = project.elements();
    const ElementId child = project.get(project.root()).children.front();

    SUBCASE("missing child") { elements.erase(child); }
    SUBCASE("wrong owner") { elements.at(child).owner = child; }
    SUBCASE("owned twice") { elements.at(project.root()).children.push_back(child); }
    SUBCASE("unreachable") { std::erase(elements.at(project.root()).children, child); }
    SUBCASE("wrong data") { elements.at(child).data = MessageData{}; }
    CHECK_THROWS_AS(Project::assemble(project.root(), elements, {}), std::invalid_argument);
}
