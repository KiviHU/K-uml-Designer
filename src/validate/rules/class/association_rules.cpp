#include "validate/rules/class/class_rules.h"

#include <algorithm>

namespace kuml {

namespace {

const PropertyData& propertyOf(const Element* end) { return end->as<PropertyData>(); }

bool isMany(const PropertyData& property) {
    return property.multiplicity && (!property.multiplicity->upper || *property.multiplicity->upper > 1);
}

// A part belongs to at most one whole at a time.
class SingleOwner : public ClassRule {
public:
    SingleOwner() : ClassRule("CLS-04", "9.9.17") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto ends = memberEnds(project, element);
            if (!ends)
                continue;
            for (std::size_t part = 0; part < 2; ++part) {
                const Element* whole = (*ends)[1 - part];
                if (propertyOf((*ends)[part]).aggregation != Aggregation::Composite || !isMany(propertyOf(whole)))
                    continue;
                const ElementId type = propertyOf(whole).type;
                Diagnostic d = report("message",
                                      {{"association", labelOf(project, id)},
                                       {"class", labelOf(project, project.find(type) ? type : whole->id)}},
                                      {id, whole->id});
                d.fix = [end = whole->id](Transaction& tx) { limitToOne(tx, end); };
                out.push_back(std::move(d));
            }
        }
    }

private:
    static void limitToOne(Transaction& tx, ElementId end) {
        const Element* element = tx.project().find(end);
        const auto* property = element ? element->tryAs<PropertyData>() : nullptr;
        if (!property || !isMany(*property))
            return;
        Multiplicity& multiplicity = *tx.edit(end).as<PropertyData>().multiplicity;
        multiplicity.lower = std::min(multiplicity.lower, std::uint32_t{1});
        multiplicity.upper = 1;
    }
};

class OneAggregateEnd : public ClassRule {
public:
    OneAggregateEnd() : ClassRule("CLS-05", "11.8.1") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto ends = memberEnds(project, element);
            // No fix: which side is the whole is up to the user.
            if (ends && propertyOf((*ends)[0]).aggregation != Aggregation::None &&
                propertyOf((*ends)[1]).aggregation != Aggregation::None)
                out.push_back(report("message", {{"association", labelOf(project, id)}},
                                     {id, (*ends)[0]->id, (*ends)[1]->id}));
        }
    }
};

// An end that has not been set. Ends and types that point to a deleted element
// are left to REF-01, so that one mistake is one problem.
class TypedEnds : public ClassRule {
public:
    TypedEnds() : ClassRule("CLS-06", "11.8.1") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements()) {
            const auto* association = element.tryAs<AssociationData>();
            if (!association)
                continue;
            for (const ElementId endId : association->memberEnds) {
                const Element* end = project.find(endId);
                if (endId && !end)
                    continue;
                const auto* property = end ? end->tryAs<PropertyData>() : nullptr;
                if (!property) {
                    out.push_back(report("no_end", {{"association", labelOf(project, id)}}, {id}));
                    continue;
                }
                const Element* type = project.find(property->type);
                if (type ? isClassifier(type->kind) : static_cast<bool>(property->type))
                    continue;
                // The name of an unnamed end would be that of the association.
                if (end->name.empty())
                    out.push_back(report("message", {{"association", labelOf(project, id)}}, {id, endId}));
                else
                    out.push_back(report("named", {{"association", labelOf(project, id)}, {"end", end->name}},
                                         {id, endId}));
            }
        }
    }
};

} // namespace

void registerAssociationRules(RuleRegistry& registry) {
    registry.add(std::make_unique<SingleOwner>());
    registry.add(std::make_unique<OneAggregateEnd>());
    registry.add(std::make_unique<TypedEnds>());
}

} // namespace kuml
