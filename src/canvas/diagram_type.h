#pragma once

#include "canvas/painter.h"
#include "core/command/transaction.h"
#include "core/project.h"
#include "layout/node_content.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

// An entry of the toolbox.
struct Tool {
    std::string id;       // "class.interface"; also the icon name
    std::string labelKey; // i18n key
    bool isEdge = false;
    // The line may start or end at an empty place, like a found or lost message.
    // canConnect() then also gets requests with one empty end, never with two.
    bool looseEnds = false;
};

// A line the user is about to draw.
struct EdgeRequest {
    std::string toolId;
    ViewId source; // empty: a loose end
    ViewId target;
    Vec2 from; // where the mouse was pressed
    Vec2 to;   // where it is now
};

enum class EdgeSide : std::uint8_t { Source, Target };

// An extra entry of the context menu.
struct MenuAction {
    std::string labelKey; // also the name of the undo step
    std::function<bool(Transaction&)> apply; // false: nothing was changed
    bool enabled = true;
    bool checked = false;
    bool inProperties = false; // also a button in the Properties panel
};

enum class EdgeEnd : std::uint8_t {
    None, OpenArrow, FilledArrow, HollowTriangle, HollowDiamond, FilledDiamond, Cross, Circle, Square,
};

struct EdgeAppearance {
    bool dashed = false;
    EdgeEnd source = EdgeEnd::None;
    EdgeEnd target = EdgeEnd::None;
    // A second mark behind the first one, further from the node: a navigability
    // arrow or cross behind a diamond, the arrow of a lost message behind its circle.
    EdgeEnd sourceExtra = EdgeEnd::None;
    EdgeEnd targetExtra = EdgeEnd::None;
};

struct EdgeLabel {
    LabelRole role = LabelRole::Name;
    std::string text;
};

// Everything the canvas needs to know about one kind of diagram. Tasks G to K
// implement one each. Implementations are stateless.
class DiagramType {
public:
    virtual ~DiagramType() = default;
    virtual DiagramKind kind() const = 0;
    virtual std::vector<Tool> tools() const = 0;

    // --- Appearance ---
    virtual NodeContent describe(const Project& project, const NodeView& node) const = 0;
    virtual void drawNode(Painter& painter, const Project& project, const Diagram& diagram,
                          const NodeView& node) const = 0;
    virtual EdgeAppearance edgeAppearance(const Project& project, const EdgeView& edge) const = 0;
    virtual std::vector<EdgeLabel> edgeLabels(const Project& project, const EdgeView& edge) const = 0;
    // The full line for edges that may not be bent, such as messages.
    virtual std::optional<std::vector<Vec2>> fixedRoute(const Project&, const Diagram&,
                                                        const EdgeView&) const {
        return std::nullopt;
    }

    // --- Editing: each creates the element and its view and returns the view ---
    virtual ViewId createNode(Transaction& tx, DiagramId diagram, const std::string& toolId,
                              Vec2 position, ViewId parent) const = 0;
    // Called while dragging, so impossible lines are never created.
    virtual bool canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const = 0;
    virtual ViewId createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const = 0;
    // Moving one end of a line to another node. The default tries out whether a
    // tool could draw the same kind of line there, and handles every kind of
    // relationship; see canvas/reconnect.h. The project must end up unchanged
    // after canReconnect(). reconnect() returns false if it changed nothing.
    virtual bool canReconnect(Project& project, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const;
    virtual bool reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const;
    // One end of a fixed line is dragged by `by`, with the mouse over the node
    // `over`. True if that changes the shape of the line instead of reconnecting it.
    virtual bool stretchEdge(const Project&, Diagram&, ViewId /*edge*/, EdgeSide, Vec2 /*by*/, ViewId /*over*/) const {
        return false;
    }
    // A node was dropped inside another container, or outside of all (empty
    // parent). Changes the owner in the model and NodeView::parent, if that makes
    // sense here. Returns false, and changes nothing, to leave it where it belongs.
    virtual bool reparent(Transaction&, DiagramId, ViewId /*node*/, ViewId /*parent*/) const { return false; }
    // While `nodes` are dragged by `shift`: what else moves, and how far, because it
    // has to stay in line with them, like the partitions next to a dragged one. May
    // correct the shift. `start` is the diagram at the start of the drag.
    struct Companions {
        std::set<ViewId> nodes;
        Vec2 shift;
    };
    virtual Companions dragCompanions(const Project&, const Diagram& /*start*/, const std::set<ViewId>& /*nodes*/,
                                      Vec2& /*shift*/) const {
        return {};
    }
    // An element dragged from the Model Explorer. Empty if it cannot be shown here.
    virtual ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element,
                               Vec2 position) const = 0;
    // Offered in the context menu when only this node or edge is selected. An empty
    // view asks for what concerns the whole diagram, when nothing is selected.
    virtual std::vector<MenuAction> menuActions(const Project&, const Diagram&, ViewId) const { return {}; }
    // Called before the commit of every change made on the canvas, and by
    // updateDiagrams() for all others. For diagrams whose positions carry meaning
    // (the time order of a sequence diagram). A second call must change nothing.
    virtual void normalize(Transaction&, DiagramId) const {}
    // The diagram is a copy whose views have new ids. For types that keep ids of
    // views anywhere else than in the usual fields.
    virtual void viewsRenamed(Transaction&, DiagramId, const std::map<ViewId, ViewId>& /*oldToNew*/) const {}
    // Ids of the rules that the user turned off or does not treat as errors.
    // canConnect() then allows what only such a rule forbids.
    virtual void setRelaxedRules(const std::set<std::string>&) {}
};

class DiagramTypeRegistry {
public:
    void add(std::unique_ptr<DiagramType> type) { types_.push_back(std::move(type)); }
    const DiagramType* find(DiagramKind kind) const {
        for (const auto& type : types_)
            if (type->kind() == kind)
                return type.get();
        return nullptr;
    }
    void setRelaxedRules(const std::set<std::string>& ids) {
        for (const auto& type : types_)
            type->setRelaxedRules(ids);
    }

private:
    std::vector<std::unique_ptr<DiagramType>> types_;
};

} // namespace kuml
