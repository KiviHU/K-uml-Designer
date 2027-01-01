#include "i18n/translator.h"
#include "ui/panels/edit_actions.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"
#include "ui/theme/icons.h"
#include "ui/theme/theme.h"
#include "ui/theme/widgets.h"

#include <imgui.h>

#include <functional>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace kuml {

namespace {

const void* treeId(std::uint64_t id) { return reinterpret_cast<const void*>(static_cast<std::uintptr_t>(id)); }

// The model as a tree. A diagram appears below the element it belongs to.
class ExplorerPanel : public Panel {
public:
    std::string id() const override { return "explorer"; }

    void draw(AppContext& context) override {
        const Project& project = context.project;
        // Something else changed the selection: open the way to the element.
        reveal_.clear();
        scrollTo_ = {};
        if (context.selection.element != shown_) {
            scrollTo_ = shown_ = context.selection.element;
            if (const Element* e = project.find(shown_))
                for (e = project.find(e->owner); e; e = project.find(e->owner))
                    reveal_.insert(e->id);
        }

        diagrams_.clear();
        for (const auto& [id, diagram] : project.diagrams()) // one without an owner still has to be reachable
            diagrams_[project.find(diagram.context) ? diagram.context : project.root()].push_back(&diagram);

        // Long names scroll instead of being cut off.
        if (ImGui::BeginChild("tree", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
            drawElement(context, project.get(project.root()));
        if (ImGui::BeginPopupContextWindow("empty", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            if (iconMenuItem(Icon::Package, tr("app.menu.package.new"))) // below the tree
                action_ = [&context] { createPackage(context, context.project.root()); };
            ImGui::EndPopup();
        }
        ImGui::EndChild();
        // Not while the tree is being drawn, as it would change below our feet.
        if (const auto action = std::exchange(action_, nullptr))
            action();
        drawDeletionDialog(context);
    }

private:
    void drawElement(AppContext& context, const Element& element) {
        const auto diagrams = diagrams_.find(element.id);
        const bool leaf = element.children.empty() && diagrams == diagrams_.end();
        const bool isRoot = !element.owner;
        const std::string name = displayName(context.project, element.id);
        const std::string type = typeName(element.kind);

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                                   ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DrawLinesToNodes;
        if (leaf)
            flags |= ImGuiTreeNodeFlags_Leaf;
        if (isRoot)
            flags |= ImGuiTreeNodeFlags_DefaultOpen;
        const bool selected = context.selection.element == element.id;
        if (selected)
            flags |= ImGuiTreeNodeFlags_Selected;
        if (reveal_.contains(element.id))
            ImGui::SetNextItemOpen(true);

        const ImVec2 row = ImGui::GetCursorScreenPos();
        const bool open = ImGui::TreeNodeEx(treeId(element.id.value), flags, "%s",
                                            iconLabel(name.empty() ? type : name).c_str());
        iconAt(iconFor(context.project, element), {row.x + ImGui::GetTreeNodeToLabelSpacing(), row.y},
               ImGui::GetColorU32(ImGuiCol_Text));
        if (scrollTo_ == element.id && !ImGui::IsItemVisible())
            ImGui::SetScrollHereY();
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            selectElement(context, element.id);
            shown_ = element.id; // already in view
        }
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::IsWindowAppearing()) {
                selectElement(context, element.id);
                shown_ = element.id;
            }
            if (ImGui::BeginMenu(tr("app.menu.diagram.new"))) {
                if (const auto kind = diagramKindMenu())
                    action_ = [&context, kind = *kind, id = element.id] { createDiagram(context, kind, id); };
                ImGui::EndMenu();
            }
            if (iconMenuItem(Icon::Package, tr("app.menu.package.new")))
                action_ = [&context, id = element.id] { createPackage(context, id); };
            linkMenu(context, element.id, action_);
            if (ImGui::MenuItem(tr("app.menu.edit.delete"), nullptr, false, !isRoot))
                action_ = [&context, id = element.id] { deleteElement(context, id); };
            ImGui::EndPopup();
        }
        if (!isRoot && ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload(kElementPayload, &element.id, sizeof(ElementId));
            ImGui::TextUnformatted((name.empty() ? type : name).c_str());
            ImGui::EndDragDropSource();
        }
        if (!name.empty()) {
            ImGui::SameLine();
            if (selected) // the dim colour is too weak on the selection
                ImGui::TextUnformatted(type.c_str());
            else
                ImGui::TextDisabled("%s", type.c_str());
        }
        if (!open)
            return;
        if (diagrams != diagrams_.end())
            for (const Diagram* diagram : diagrams->second)
                drawDiagram(context, *diagram);
        for (const ElementId child : element.children)
            if (const Element* e = context.project.find(child))
                drawElement(context, *e);
        ImGui::TreePop();
    }

    // The active diagram is bold. The accent colour of the icon tells a diagram
    // from the behaviour it shows.
    void drawDiagram(AppContext& context, const Diagram& diagram) {
        constexpr ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen |
                                             ImGuiTreeNodeFlags_SpanAvailWidth |
                                             ImGuiTreeNodeFlags_DrawLinesToNodes;
        const bool active = context.selection.diagram == diagram.id;
        const std::string type = typeName(diagram.kind);
        ImGui::PushFont(fontFor(active ? FontStyle::Bold : FontStyle::Regular), 0.0f);
        const ImVec2 row = ImGui::GetCursorScreenPos();
        ImGui::TreeNodeEx(treeId(diagram.id.value), flags, "%s",
                          iconLabel(diagram.name.empty() ? type : diagram.name).c_str());
        iconAt(iconFor(diagram.kind), {row.x + ImGui::GetTreeNodeToLabelSpacing(), row.y},
               ImGui::GetColorU32(toImGui(accentShades(context.settings).base)));
        ImGui::PopFont();
        if (ImGui::IsItemClicked())
            selectDiagram(context, diagram.id);
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem(tr("app.menu.diagram.delete")))
                action_ = [&context, id = diagram.id] { deleteDiagram(context, id); };
            ImGui::EndPopup();
        }
        if (!diagram.name.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", type.c_str());
        }
    }

    std::function<void()> action_; // chosen from a context menu
    ElementId shown_;    // the selection this panel has already reacted to
    ElementId scrollTo_; // only in the current frame, like the following
    std::set<ElementId> reveal_;
    std::map<ElementId, std::vector<const Diagram*>> diagrams_;
};

} // namespace

std::unique_ptr<Panel> createExplorerPanel() { return std::make_unique<ExplorerPanel>(); }

} // namespace kuml
