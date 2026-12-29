#include "core/query/query.h"
#include "validate/rules/class/class_edits.h"
#include "validate/rules/class/class_rules.h"

#include <compare>
#include <map>
#include <tuple>

namespace kuml {

namespace {

const std::optional<Multiplicity>* multiplicityOf(const Element& element) {
    if (const auto* property = element.tryAs<PropertyData>())
        return &property->multiplicity;
    if (const auto* parameter = element.tryAs<ParameterData>())
        return &parameter->multiplicity;
    return nullptr;
}

bool isReversed(const Element& element) {
    const auto* multiplicity = multiplicityOf(element);
    return multiplicity && *multiplicity && (*multiplicity)->upper && (*multiplicity)->lower > *(*multiplicity)->upper;
}

class OrderedBounds : public ClassRule {
public:
    OrderedBounds() : ClassRule("CLS-07", "7.8.8") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            if (!isReversed(element))
                continue;
            Diagnostic d = report(
                "message", {{"element", labelOf(project, id)}, {"multiplicity", toUmlText(**multiplicityOf(element))}},
                {id});
            d.fix = [target = id](Transaction& tx) { swapBounds(tx, target); };
            out.push_back(std::move(d));
        }
    }

private:
    static void swapBounds(Transaction& tx, ElementId id) {
        const Element* element = tx.project().find(id);
        if (!element || !isReversed(*element))
            return;
        const Multiplicity old = **multiplicityOf(*element);
        const Multiplicity swapped{*old.upper, old.lower};
        Element& target = tx.edit(id);
        if (auto* property = std::get_if<PropertyData>(&target.data))
            property->multiplicity = swapped;
        else
            target.as<ParameterData>().multiplicity = swapped;
    }
};

// What tells two members of a classifier apart (7.8.10, members_distinguishable). Attributes and literals
// differ by name, operations also by their parameters (9.9.2). The names of the
// parameters and the result do not count, as in most programming languages.
struct Signature {
    using Bounds = std::tuple<std::uint32_t, bool, std::uint32_t>; // lower, unlimited, upper
    ElementKind kind;
    std::string name;
    std::vector<std::tuple<ElementId, ParameterDirection, Bounds>> parameters;
    friend auto operator<=>(const Signature&, const Signature&) = default;
};

std::optional<Signature> signatureOf(const Project& project, const Element& member) {
    using K = ElementKind;
    if (member.name.empty() ||
        (member.kind != K::Property && member.kind != K::Operation && member.kind != K::EnumerationLiteral))
        return std::nullopt;
    Signature signature{member.kind, member.name, {}};
    for (const ElementId id : member.children) {
        const Element* child = project.find(id);
        const auto* p = child ? child->tryAs<ParameterData>() : nullptr;
        if (!p || p->direction == ParameterDirection::Return)
            continue;
        const Multiplicity m = p->multiplicity.value_or(Multiplicity{});
        signature.parameters.emplace_back(p->type, p->direction,
                                          Signature::Bounds{m.lower, !m.upper, m.upper.value_or(0)});
    }
    return signature;
}

class DistinctMembers : public ClassRule {
public:
    DistinctMembers() : ClassRule("CLS-08", "7.8.10, 9.9.2") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            if (!element.tryAs<ClassifierData>())
                continue;
            std::map<Signature, std::vector<ElementId>> members;
            for (const ElementId child : element.children)
                if (const Element* member = project.find(child))
                    if (auto signature = signatureOf(project, *member))
                        members[std::move(*signature)].push_back(child);
            for (auto& [signature, same] : members) {
                if (same.size() < 2)
                    continue;
                const char* message = signature.kind == ElementKind::Operation ? "operation"
                                      : signature.kind == ElementKind::Property ? "attribute"
                                                                                : "literal";
                Diagnostic d = report(message, {{"class", labelOf(project, id)}, {"name", signature.name}}, {});
                // The first one keeps its name; a later one is to blame.
                d.elements.assign(same.begin() + 1, same.end());
                d.elements.push_back(same.front());
                d.fix = [same = std::move(same)](Transaction& tx) { renameCopies(tx, same); };
                out.push_back(std::move(d));
            }
        }
    }

private:
    static void renameCopies(Transaction& tx, const std::vector<ElementId>& same) {
        const Project& project = tx.project();
        std::vector<Signature> kept;
        for (const ElementId id : same) {
            const Element* member = project.find(id);
            const auto signature = member ? signatureOf(project, *member) : std::nullopt;
            if (!signature)
                continue;
            bool taken = false;
            for (const Signature& other : kept)
                taken = taken || other == *signature;
            if (taken)
                tx.edit(id).name = freeChildName(project, member->owner, member->name);
            else
                kept.push_back(*signature);
        }
    }
};

} // namespace

void registerMemberRules(RuleRegistry& registry) {
    registry.add(std::make_unique<OrderedBounds>());
    registry.add(std::make_unique<DistinctMembers>());
}

} // namespace kuml
