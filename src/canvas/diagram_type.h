#pragma once

#include "canvas/painter.h"
#include "core/command/transaction.h"
#include "core/project.h"
#include "layout/node_content.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

// An entry of the toolbox.
struct Tool {
    std::string id;       // "class.interface"; also the icon name
    std::string labelKey; // i18n key
    bool isEdge = false;
};

enum class EdgeEnd : std::uint8_t {
    None, OpenArrow, FilledArrow, HollowTriangle, HollowDiamond, FilledDiamond, Cross, Circle,
};

struct EdgeAppearance {
    bool dashed = false;
    EdgeEnd source = EdgeEnd::None;
    EdgeEnd target = EdgeEnd::None;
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
    virtual bool canConnect(const Project& project, const Diagram& diagram, const std::string& toolId,
                            ViewId source, ViewId target) const = 0;
    virtual ViewId createEdge(Transaction& tx, DiagramId diagram, const std::string& toolId,
                              ViewId source, ViewId target) const = 0;
    // An element dragged from the Model Explorer. Empty if it cannot be shown here.
    virtual ViewId dropElement(Transaction& tx, DiagramId diagram, ElementId element,
                               Vec2 position) const = 0;
    // Called before the commit of every change made on the canvas, for diagrams
    // whose positions carry meaning (the time order of a sequence diagram).
    virtual void normalize(Transaction&, DiagramId) const {}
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

private:
    std::vector<std::unique_ptr<DiagramType>> types_;
};

} // namespace kuml
