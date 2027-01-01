#include "builder.h"
#include "core/command/merge.h"
#include "core/model/fields.h"
#include "core/sample.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

std::set<DiagramId> allDiagrams(const Project& project) {
    std::set<DiagramId> ids;
    for (const auto& [id, diagram] : project.diagrams())
        ids.insert(id);
    return ids;
}

ElementId childNamed(const Project& project, ElementId owner, const std::string& name) {
    for (const ElementId id : project.get(owner).children)
        if (project.get(id).name == name)
            return id;
    return {};
}

MergeResult merge(Builder& into, const Project& source, const std::set<DiagramId>& diagrams) {
    return into.change([&](Transaction& tx) { return mergeProject(tx, source, diagrams, "Shop"); });
}

} // namespace

TEST_CASE("a whole project is copied into a package of its own") {
    Builder target;
    target.cls("Customer"); // the same name does not clash
    const Project before = target.project;
    const Project source = makeSampleProject();
    const MergeResult result = merge(target, source, allDiagrams(source));
    const Project& merged = target.project;

    CHECK(merged.get(result.package).owner == merged.root());
    CHECK(merged.get(result.package).name == "Shop");
    CHECK(result.diagrams.size() == source.diagrams().size());
    // Five primitive types are shared, and the root became the package.
    CHECK(merged.elements().size() == before.elements().size() + source.elements().size() - 5);
    for (const auto& [id, element] : merged.elements())
        visitReferences(element, [&](const char* field, ElementId to) {
            CAPTURE(field);
            CHECK(merged.find(to));
        });
    std::size_t number = 0;
    for (const auto& [id, from] : source.diagrams()) {
        const Diagram& to = merged.get(result.diagrams[number++]);
        CHECK(to.name == from.name);
        CHECK(to.nodes.size() == from.nodes.size());
        CHECK(to.edges.size() == from.edges.size());
        const auto& views = result.views.at(to.id);
        for (const auto& [view, node] : from.nodes) {
            const NodeView& copy = to.nodes.at(views.at(view));
            CHECK(copy.bounds == node.bounds);
            CHECK(merged.get(copy.element).name == source.get(node.element).name);
            CHECK(copy.parent == (node.parent ? views.at(node.parent) : ViewId{}));
        }
        for (const auto& [view, edge] : from.edges) {
            const EdgeView& copy = to.edges.at(views.at(view));
            CHECK(copy.bends == edge.bends);
            CHECK(copy.source == (edge.source ? views.at(edge.source) : ViewId{}));
        }
    }
    CHECK_NOTHROW(Project::assemble(merged.root(), merged.elements(), merged.diagrams()));

    // Once more: another package, nothing shared but the primitive types.
    const MergeResult again = merge(target, source, allDiagrams(source));
    CHECK(merged.get(again.package).name == "Shop2");
    while (target.stack.canUndo() && !(target.project == before))
        target.stack.undo(target.project);
    CHECK(target.project == before);
}

TEST_CASE("a chosen diagram brings what it needs and nothing else") {
    Builder source;
    const ElementId inner = source.add(K::Package, source.root(), "Inner");
    const ElementId shown = source.add(K::Class, inner, "Shown");
    const ElementId type = source.add(K::Class, source.root(), "Type");
    source.add(K::Property, shown, "attribute", PropertyData{type});
    source.add(K::Property, shown, "number", PropertyData{source.primitive("Integer")});
    source.add(K::Class, inner, "Neighbour");
    source.add(K::Class, source.root(), "Unrelated");
    const DiagramId wanted = source.change([&](Transaction& tx) {
        const DiagramId id = tx.createDiagram(DiagramKind::Class, inner, "Wanted").id;
        tx.addNode(id, shown, {{10, 20}, {100, 50}});
        return id;
    });
    source.change([&](Transaction& tx) { return tx.createDiagram(DiagramKind::Class, source.root(), "Other").id; });

    Builder target;
    const MergeResult result = merge(target, source.project, {wanted});
    const Project& merged = target.project;
    REQUIRE(result.diagrams.size() == 1);
    const ElementId package = childNamed(merged, result.package, "Inner");
    REQUIRE(package);
    CHECK(merged.get(result.diagrams[0]).context == package);
    const ElementId copy = childNamed(merged, package, "Shown");
    REQUIRE(copy);
    CHECK(merged.get(childNamed(merged, copy, "attribute")).as<PropertyData>().type ==
          childNamed(merged, result.package, "Type"));
    CHECK(merged.get(childNamed(merged, copy, "number")).as<PropertyData>().type == target.primitive("Integer"));
    CHECK_FALSE(childNamed(merged, package, "Neighbour"));
    CHECK_FALSE(childNamed(merged, result.package, "Unrelated"));
    CHECK_FALSE(childNamed(merged, result.package, "Integer"));
}

TEST_CASE("dangling references of a damaged project become empty") {
    Builder source;
    const ElementId a = source.cls("A");
    source.add(K::Property, a, "broken", PropertyData{ElementId{99999}});
    const DiagramId diagram = source.change([&](Transaction& tx) {
        const DiagramId id = tx.createDiagram(DiagramKind::Class, ElementId{88888}, "D").id;
        tx.addNode(id, ElementId{77777}, {{0, 0}, {10, 10}}, ViewId{66666});
        tx.addNode(id, a, {{0, 0}, {10, 10}});
        return id;
    });
    Builder target;
    const MergeResult result = merge(target, source.project, {diagram});
    CHECK(target.project.get(result.diagrams[0]).context == result.package);
    CHECK_FALSE(target.project.get(findByName(target.project, K::Property, "broken")).as<PropertyData>().type);
}
