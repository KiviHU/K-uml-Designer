#include "diagrams/common/registry.h"
#include "ui/theme/icons.h"

#include "headless.h"

#include <doctest/doctest.h>

using namespace kuml;

TEST_CASE("every tool and every kind of element has an icon") {
    const DiagramTypeRegistry types = createDiagramTypes();
    for (const DiagramKind kind : {DiagramKind::Class, DiagramKind::UseCase, DiagramKind::StateMachine,
                                   DiagramKind::Activity, DiagramKind::Sequence}) {
        CHECK(iconFor(kind) != Icon::None);
        REQUIRE(types.find(kind));
        for (const Tool& tool : types.find(kind)->tools()) {
            CAPTURE(tool.id);
            CHECK(iconForTool(tool.id) != Icon::None);
        }
    }
    CHECK(iconForTool("") == Icon::Select);
    CHECK(iconForTool("no.such") == Icon::None);

    const Project project = Project::create();
    for (int i = 0; i <= static_cast<int>(ElementKind::InteractionUse); ++i) {
        CAPTURE(i);
        Element element;
        element.kind = static_cast<ElementKind>(i);
        element.data = defaultData(element.kind);
        CHECK(iconFor(project, element) != Icon::None);
    }
}

TEST_CASE("an icon stays inside its square") {
    test::Headless ui;
    for (int i = 1; i < kIconCount; ++i) {
        CAPTURE(i);
        ui.frame([&] {
            ImDrawList& list = *ImGui::GetWindowDrawList();
            const int before = list.VtxBuffer.Size;
            constexpr float kSize = 32.0f;
            drawIcon(list, static_cast<Icon>(i), {100, 100}, kSize, IM_COL32_WHITE);
            CHECK(list.VtxBuffer.Size > before);
            bool inside = true;
            for (int k = before; k < list.VtxBuffer.Size; ++k) {
                const ImVec2 v = list.VtxBuffer[k].pos;
                inside = inside && v.x >= 99 && v.y >= 99 && v.x <= 101 + kSize && v.y <= 101 + kSize;
            }
            CHECK(inside);
        });
    }
}

TEST_CASE("an association shows the aggregation of its ends") {
    Project project = Project::create();
    Transaction tx(project);
    const ElementId association = tx.create(ElementKind::Association, project.root()).id;
    const ElementId end = tx.create(ElementKind::Property, association).id;
    tx.edit(association).as<AssociationData>().memberEnds[0] = end;
    CHECK(iconFor(project, project.get(association)) == Icon::Association);
    tx.edit(end).as<PropertyData>().aggregation = Aggregation::Shared;
    CHECK(iconFor(project, project.get(association)) == Icon::Aggregation);
    tx.edit(end).as<PropertyData>().aggregation = Aggregation::Composite;
    CHECK(iconFor(project, project.get(association)) == Icon::Composition);
}
