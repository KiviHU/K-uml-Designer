#pragma once

#include "core/command/transaction.h"

#include <string>

namespace kuml::test {

// Builds small models with one line per element. Nothing is ever rolled back.
struct Builder {
    Project project = Project::create();
    CommandStack stack;

    template <class F> auto change(F&& f) {
        Transaction tx(project);
        const auto result = f(tx);
        tx.commit(stack, "test");
        return result;
    }
    ElementId add(ElementKind kind, ElementId owner, std::string name = {}) {
        return change([&](Transaction& tx) { return tx.create(kind, owner, std::move(name)).id; });
    }
    template <class Data> ElementId add(ElementKind kind, ElementId owner, std::string name, Data data) {
        return change([&](Transaction& tx) {
            Element& element = tx.create(kind, owner, std::move(name));
            element.template as<Data>() = std::move(data);
            return element.id;
        });
    }
    ElementId root() const { return project.root(); }
    ElementId cls(std::string name) { return add(ElementKind::Class, root(), std::move(name)); }
    ElementId interfaceType(std::string name) { return add(ElementKind::Interface, root(), std::move(name)); }
    ElementId extend(ElementId specific, ElementId general) {
        return add(ElementKind::Generalization, root(), {}, RelationshipData{specific, general});
    }
    ElementId realize(ElementId specific, ElementId contract) {
        return add(ElementKind::InterfaceRealization, root(), {}, RelationshipData{specific, contract});
    }
    ElementId op(ElementId owner, std::string name, Visibility visibility = Visibility::Public) {
        return change([&](Transaction& tx) {
            Element& element = tx.create(ElementKind::Operation, owner, std::move(name));
            element.visibility = visibility;
            return element.id;
        });
    }
    ElementId param(ElementId operation, std::string name, ElementId type,
                    ParameterDirection direction = ParameterDirection::In) {
        return add(ElementKind::Parameter, operation, std::move(name), ParameterData{type, direction, {}, {}});
    }
    ElementId primitive(const std::string& name) const {
        for (const auto& [id, element] : project.elements())
            if (element.kind == ElementKind::PrimitiveType && element.name == name)
                return id;
        return {};
    }
};

inline ElementId findByName(const Project& project, ElementKind kind, const std::string& name) {
    for (const auto& [id, element] : project.elements())
        if (element.kind == kind && element.name == name)
            return id;
    return {};
}

} // namespace kuml::test
