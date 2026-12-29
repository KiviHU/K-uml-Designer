#include "canvas/canvas_fonts.h"
#include "canvas/imgui_painter.h"
#include "canvas/scene.h"
#include "ui/panels/navigation.h"
#include "ui/panels/panel.h"
#include "ui/theme/theme.h"

#include <imgui.h>

#include <algorithm>

namespace kuml {

namespace {

// The whole active diagram; clicking or dragging moves its canvas.
class MinimapPanel : public Panel {
public:
    std::string id() const override { return "minimap"; }

    void draw(AppContext& context) override {
        drawDeletionDialog(context);
        const Diagram* diagram = context.project.find(context.selection.diagram);
        const DiagramType* type = diagram ? context.diagramTypes.find(diagram->kind) : nullptr;
        const auto canvas = context.canvases.find(context.selection.diagram);
        const ImVec2 size = ImGui::GetContentRegionAvail();
        if (!type || canvas == context.canvases.end() || size.x < 1.0f || size.y < 1.0f)
            return;

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##minimap", size);
        const Scene scene = 
            buildScene(context.project, *diagram, *type, ImGuiTextMeasurer(), &canvas->second.routes());
        const Rect shown = canvas->second.visibleArea();
        // Must not depend on `shown`: the map would move away below the mouse.
        const Rect area = grow(scene.bounds().value_or(Rect{{0, 0}, {400, 300}}), 40.0f);

        Viewport map;
        map.origin = {origin.x, origin.y};
        map.zoom = std::min({size.x / area.size.x, size.y / area.size.y, 0.5f});
        map.scroll = area.center() - Vec2{size.x, size.y} * (0.5f / map.zoom);
        if (ImGui::IsItemActive()) {
            const ImVec2 mouse = ImGui::GetMousePos();
            canvas->second.centerOn(map.toWorld({mouse.x, mouse.y}));
        }

        const DiagramColors colors = diagramColors(context.settings);
        ImDrawList& list = *ImGui::GetWindowDrawList();
        const ImVec2 end{origin.x + size.x, origin.y + size.y};
        list.PushClipRect(origin, end, true);
        list.AddRectFilled(origin, end, toIm(colors.background));
        for (const SceneNode& node : scene.nodes) {
            const ImVec2 low = toIm(map.toScreen(node.outline.bounds.min()));
            const ImVec2 high = toIm(map.toScreen(node.outline.bounds.max()));
            list.AddRectFilled(low, high, toIm(colors.nodeFill));
            list.AddRect(low, high, toIm(context.selection.views.contains(node.id) ? colors.selection
                                                                                   : colors.nodeBorder));
        }
        for (const SceneEdge& edge : scene.edges)
            for (std::size_t i = 1; i < edge.route.size(); ++i)
                list.AddLine(toIm(map.toScreen(edge.route[i - 1])), toIm(map.toScreen(edge.route[i])),
                             toIm(colors.edge));
        const ImVec2 low = toIm(map.toScreen(shown.min()));
        const ImVec2 high = toIm(map.toScreen(shown.max()));
        list.AddRectFilled(low, high, toIm(withAlpha(colors.selection, 0.1f)));
        list.AddRect(low, high, toIm(colors.selection));
        list.PopClipRect();
    }
};

} // namespace

std::unique_ptr<Panel> createMinimapPanel() { return std::make_unique<MinimapPanel>(); }

} // namespace kuml
