#pragma once

#include "core/model/fields.h"
#include "core/project.h"
#include "io/xmi/xmi_file.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace kuml::testing {

inline std::string readFixture(const std::string& name) {
    std::ifstream file(std::string(KUML_FIXTURES_DIR) + "/xmi/" + name, std::ios::binary);
    REQUIRE(file);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

inline std::string describe(const std::vector<XmiMessage>& messages) {
    std::string text;
    for (const XmiMessage& message : messages) {
        text += message.messageKey;
        for (const auto& [name, value] : message.args)
            text += ' ' + name + '=' + value;
        text += '\n';
    }
    return text;
}

// The warnings without those that only say what Modelio will do with the file.
inline std::vector<XmiMessage> withoutModelioLimits(std::vector<XmiMessage> messages) {
    std::erase_if(messages, [](const XmiMessage& m) { return m.messageKey.starts_with("xmi.export.modelio_"); });
    return messages;
}

inline std::size_t count(const std::vector<XmiMessage>& messages, const std::string& key) {
    return static_cast<std::size_t>(std::ranges::count(messages, "xmi." + key, &XmiMessage::messageKey));
}

// The argument `name` of every message with this key, in order.
inline std::vector<std::string> arguments(const std::vector<XmiMessage>& messages, const std::string& key,
                                          const std::string& name) {
    std::vector<std::string> result;
    for (const XmiMessage& message : messages)
        if (message.messageKey == "xmi." + key)
            for (const auto& [argument, value] : message.args)
                if (argument == name)
                    result.push_back(value);
    return result;
}

inline const Element* findNamed(const Project& project, ElementKind kind, const char* name) {
    for (const auto& [id, element] : project.elements())
        if (element.kind == kind && element.name == name)
            return &element;
    return nullptr;
}

inline const Element& named(const Project& project, ElementKind kind, const char* name) {
    const Element* element = findNamed(project, kind, name);
    REQUIRE_MESSAGE(element, name);
    return *element;
}

// The elements in tree order, with ids replaced by their position in that
// order and without external ids. Equal lists mean equal models.
inline std::vector<Element> structure(const Project& project) {
    std::vector<ElementId> order;
    std::vector<ElementId> open{project.root()};
    while (!open.empty()) {
        const ElementId id = open.back();
        open.pop_back();
        order.push_back(id);
        const auto& children = project.get(id).children;
        open.insert(open.end(), children.rbegin(), children.rend());
    }
    std::map<ElementId, ElementId> position{{ElementId{}, ElementId{}}};
    for (std::size_t i = 0; i < order.size(); ++i)
        position[order[i]] = ElementId{i + 1};
    const auto map = [&](ElementId& id) { id = position.contains(id) ? position.at(id) : ElementId{999999}; };

    std::vector<Element> result;
    for (const ElementId id : order) {
        Element element = project.get(id);
        element.externalId.clear();
        map(element.id);
        map(element.owner);
        for (ElementId& child : element.children)
            map(child);
        std::visit(
            [&](auto& data) {
                visitFields(data, [&](const char*, auto& field) {
                    using F = std::remove_cvref_t<decltype(field)>;
                    if constexpr (std::same_as<F, ElementId>) {
                        if (field)
                            map(field);
                    } else if constexpr (std::same_as<F, std::vector<ElementId>> ||
                                         std::same_as<F, std::array<ElementId, 2>>) {
                        for (ElementId& target : field)
                            if (target)
                                map(target);
                    } else if constexpr (std::same_as<F, std::vector<Trigger>>) {
                        for (Trigger& trigger : field)
                            if (trigger.event)
                                map(trigger.event);
                    }
                });
            },
            element.data);
        result.push_back(std::move(element));
    }
    return result;
}

inline void checkSameStructure(const Project& expected, const Project& actual) {
    const std::vector<Element> a = structure(expected);
    const std::vector<Element> b = structure(actual);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        CAPTURE(i);
        CAPTURE(kindName(a[i].kind));
        CAPTURE(a[i].name);
        REQUIRE(a[i] == b[i]);
    }
}

} // namespace kuml::testing
