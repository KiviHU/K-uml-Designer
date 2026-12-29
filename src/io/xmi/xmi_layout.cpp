#include "io/xmi/xmi_layout.h"

#include "core/model/fields.h"
#include "io/kuml/kuml_file.h"
#include "io/xmi/xmi_support.h"

#include <algorithm>
#include <charconv>
#include <set>
#include <sstream>

namespace kuml::xmi {

namespace {

// Larger numbers in a file are damage; new ids are counted on from the largest.
constexpr std::uint64_t kMaxId = std::uint64_t{1} << 48;

} // namespace

std::string idMapText(const std::map<ElementId, std::string>& ids, const std::map<ElementId, std::string>& predefined,
                      const Project& project) {
    std::map<ElementId, std::string> entries;
    for (const auto& [id, xmiId] : ids)
        entries[id] = (project.get(id).externalId == xmiId ? '+' : '-') + xmiId;
    for (const auto& [id, name] : predefined)
        entries[id] = '*' + name;
    std::string text;
    for (const auto& [id, entry] : entries)
        text += (text.empty() ? "" : " ") + std::to_string(id.value) + entry;
    return text;
}

std::string layoutText(const Project& project, std::vector<XmiMessage>& warnings) {
    Element root;
    root.id = project.root();
    root.kind = ElementKind::Package;
    root.data = defaultData(root.kind);
    std::map<DiagramId, Diagram> diagrams = project.diagrams();
    for (auto& [id, diagram] : diagrams) {
        const std::string name = cleanText(diagram.name);
        if (name != diagram.name)
            warnings.push_back(message("export.text_repaired", {{"name", name}}));
        diagram.name = name;
    }
    return toKuml(Project::assemble(root.id, {{root.id, root}}, std::move(diagrams)));
}

void restoreIds(std::map<ElementId, Element>& elements, ElementId& root, const std::string& idMap,
                const std::string& rootOrder, const std::map<std::string, ElementId>& find) {
    std::map<ElementId, ElementId> renamed; // current id -> old id
    std::set<ElementId> taken;
    std::map<std::string, std::vector<ElementId>> predefined; // by name, the last first
    for (auto it = elements.rbegin(); it != elements.rend(); ++it)
        if (it->second.kind == ElementKind::PrimitiveType && it->second.externalId.empty())
            predefined[it->second.name].push_back(it->first);
    std::istringstream entries(idMap);
    std::string entry;
    while (entries >> entry) {
        std::uint64_t number = 0;
        const char* end = entry.data() + entry.size();
        const auto [mark, error] = std::from_chars(entry.data(), end, number);
        if (error != std::errc{} || mark == end || number == 0 || number > kMaxId)
            continue;
        const std::string text(mark + 1, end);
        ElementId current;
        if (*mark == '*') {
            if (const auto it = predefined.find(text); it != predefined.end() && !it->second.empty()) {
                current = it->second.back();
                it->second.pop_back();
            }
        } else if (const auto it = find.find(text); it != find.end()) {
            current = it->second;
        }
        const ElementId old{number};
        if (!current || renamed.contains(current) || !taken.insert(old).second)
            continue;
        renamed[current] = old;
        if (*mark == '-')
            elements.at(current).externalId.clear();
    }

    std::uint64_t next = taken.empty() ? 1 : taken.rbegin()->value + 1; // for elements that are new
    for (const auto& [id, element] : elements)
        if (!renamed.contains(id))
            renamed[id] = ElementId{next++};

    const auto rename = [&](ElementId& id) {
        if (const auto it = renamed.find(id); it != renamed.end())
            id = it->second;
    };
    std::map<ElementId, Element> result;
    for (auto& [current, element] : elements) {
        rename(element.id);
        rename(element.owner);
        for (ElementId& child : element.children)
            rename(child);
        std::visit(
            [&](auto& data) {
                visitFields(data, [&](const char*, auto& field) {
                    using F = std::remove_cvref_t<decltype(field)>;
                    if constexpr (std::same_as<F, ElementId>) {
                        rename(field);
                    } else if constexpr (std::same_as<F, std::vector<ElementId>> ||
                                         std::same_as<F, std::array<ElementId, 2>>) {
                        for (ElementId& id : field)
                            rename(id);
                    } else if constexpr (std::same_as<F, std::vector<Trigger>>) {
                        for (Trigger& trigger : field)
                            rename(trigger.event);
                    }
                });
            },
            element.data);
        result.emplace(element.id, std::move(element));
    }
    elements = std::move(result);
    rename(root);

    // The order below the root; predefined types were put first by the reader.
    std::map<ElementId, std::size_t> position;
    std::istringstream order(rootOrder);
    for (std::uint64_t number = 0; order >> number;)
        position.emplace(ElementId{number}, position.size());
    const auto place = [&](ElementId id) {
        const auto it = position.find(id);
        return it == position.end() ? position.size() : it->second;
    };
    std::ranges::stable_sort(elements.at(root).children, {}, place);
}

bool readLayout(const std::string& text, const std::map<ElementId, Element>& elements,
                std::map<DiagramId, Diagram>& diagrams, std::vector<XmiMessage>& warnings) {
    try {
        diagrams = fromKuml(text).diagrams();
    } catch (const std::exception&) {
        warnings.push_back(message("import.layout_invalid"));
        return false;
    }
    std::size_t lost = 0;
    const auto exists = [&](ElementId id) { return !id || elements.contains(id); };
    lost += std::erase_if(diagrams, [&](const auto& entry) {
        return !elements.contains(entry.second.context);
    });
    for (auto& [id, diagram] : diagrams) {
        std::set<ViewId> removed;
        for (const auto& [view, node] : diagram.nodes)
            if (!exists(node.element))
                removed.insert(view);
        for (const ViewId view : removed)
            diagram.nodes.erase(view);
        for (auto& [view, node] : diagram.nodes)
            if (removed.contains(node.parent))
                node.parent = {};
        lost += removed.size();
        lost += std::erase_if(diagram.edges, [&](const auto& entry) {
            const EdgeView& edge = entry.second;
            return !exists(edge.element) || removed.contains(edge.source) || removed.contains(edge.target);
        });
    }
    if (lost > 0)
        warnings.push_back(message("import.layout_partial", {{"count", std::to_string(lost)}}));
    return true;
}

} // namespace kuml::xmi
