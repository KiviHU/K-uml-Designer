#include "xmi_testing.h"

#include <algorithm>

using namespace kuml;
using namespace kuml::testing;
using K = ElementKind;
using Names = std::vector<std::string>;

namespace {

const Element& typeOf(const Project& project, const Element& element) {
    const auto* property = element.tryAs<PropertyData>();
    return project.get(property ? property->type : element.as<ParameterData>().type);
}

} // namespace

TEST_CASE("sample: class diagram") {
    const XmiImportResult result = importXmi(readFixture("class.xmi"));
    const Project& project = result.project;
    CHECK_MESSAGE(result.warnings.empty(), describe(result.warnings));
    CHECK(project.get(project.root()).name == "Shop");

    const Element& order = named(project, K::Class, "Order");
    CHECK(order.externalId == "cl_order");
    CHECK(order.stereotype == "entity");
    CHECK(named(project, K::Class, "Document").as<ClassifierData>().isAbstract);
    CHECK(named(project, K::Class, "Item").as<ClassifierData>().isLeaf);

    const Element& tags = named(project, K::Property, "tags");
    CHECK(tags.owner == order.id);
    CHECK(tags.visibility == Visibility::Protected);
    CHECK(tags.as<PropertyData>().isOrdered);
    CHECK_FALSE(tags.as<PropertyData>().isUnique);
    CHECK(tags.as<PropertyData>().multiplicity == Multiplicity{0, std::nullopt}); // value left out means 0
    CHECK(typeOf(project, tags).name == "String");
    CHECK(typeOf(project, tags).externalId.empty()); // the predefined type, not a copy
    CHECK_FALSE(named(project, K::Property, "status").as<PropertyData>().multiplicity);
    CHECK(named(project, K::Property, "status").as<PropertyData>().defaultValue == "Open");
    CHECK(typeOf(project, named(project, K::Property, "currency")).name == "String");

    const Element& add = named(project, K::Operation, "addItem");
    REQUIRE(add.children.size() == 3);
    CHECK(project.get(add.children[1]).as<ParameterData>().direction == ParameterDirection::InOut);
    CHECK(project.get(add.children[1]).as<ParameterData>().defaultValue == "1");
    CHECK(project.get(add.children[2]).as<ParameterData>().direction == ParameterDirection::Return);
    CHECK(typeOf(project, project.get(add.children[2])).name == "Boolean");

    const auto& generalization = named(project, K::Generalization, "").as<RelationshipData>();
    CHECK(generalization.source == order.id);
    CHECK(generalization.target == named(project, K::Class, "Document").id); // forward reference
    const auto& realization = named(project, K::InterfaceRealization, "").as<RelationshipData>();
    CHECK(realization.source == order.id);
    CHECK(realization.target == named(project, K::Interface, "Payable").id);

    const Element& places = named(project, K::Association, "places");
    const auto& ends = places.as<AssociationData>().memberEnds;
    CHECK(project.get(ends[0]).as<PropertyData>().navigability == Navigability::Unspecified);
    CHECK(project.get(ends[1]).as<PropertyData>().navigability == Navigability::Navigable);
    CHECK(project.get(ends[1]).as<PropertyData>().association == places.id);
    const Element& items = named(project, K::Property, "items");
    CHECK(items.as<PropertyData>().aggregation == Aggregation::Composite);
    CHECK(items.as<PropertyData>().navigability == Navigability::Navigable); // owned by the class

    CHECK(named(project, K::Comment, "").as<CommentData>().annotatedElements ==
          std::vector<ElementId>{order.id, named(project, K::Class, "Customer").id});
}

TEST_CASE("sample: class diagram in the Eclipse form with Modelio annotations") {
    const XmiImportResult result = importXmi(readFixture("class-eclipse.xmi"));
    const Project& project = result.project;
    CHECK_MESSAGE(result.warnings.empty(), describe(result.warnings));
    CHECK(named(project, K::Class, "Order").stereotype == "entity");
    CHECK(typeOf(project, named(project, K::Property, "number")).name == "Integer");
    CHECK(named(project, K::Property, "orders").as<PropertyData>().multiplicity == Multiplicity{0, std::nullopt});
}

TEST_CASE("sample: use case diagram") {
    const XmiImportResult result = importXmi(readFixture("usecase.xmi"));
    const Project& project = result.project;
    CHECK_MESSAGE(result.warnings.empty(), describe(result.warnings));
    CHECK_FALSE(result.hasLayout);
    const ElementId order = named(project, K::UseCase, "Place order").id;
    CHECK(named(project, K::UseCase, "Pay").as<UseCaseData>().subjects ==
          std::vector<ElementId>{named(project, K::Class, "Shop").id});
    const Element& include = named(project, K::Include, "");
    CHECK(include.as<RelationshipData>().source == order);
    CHECK(include.as<RelationshipData>().target == named(project, K::UseCase, "Pay").id);
    const auto& extend = named(project, K::Extend, "").as<ExtendData>();
    CHECK(extend.target == order);
    CHECK(extend.condition == "has a coupon");
    CHECK(extend.extensionPoints == std::vector<ElementId>{named(project, K::ExtensionPoint, "discount").id});
}

TEST_CASE("sample: state machine") {
    const XmiImportResult result = importXmi(readFixture("state.xmi"));
    const Project& project = result.project;
    CHECK(arguments(result.warnings, "import.property_lost", "property") == Names{"entry.name"});
    CHECK(result.warnings.size() == 1);
    const Element& machine = named(project, K::StateMachine, "Order lifecycle");
    CHECK(machine.as<BehaviorData>().context == named(project, K::Class, "Order").id);
    CHECK(named(project, K::State, "Open").as<StateData>().entry == "reserveItems()");
    std::vector<Trigger> triggers;
    std::vector<std::string> guards, effects;
    for (const auto& [id, element] : project.elements())
        if (const auto* t = element.tryAs<TransitionData>()) {
            triggers.insert(triggers.end(), t->triggers.begin(), t->triggers.end());
            if (!t->guard.empty())
                guards.push_back(t->guard);
            if (!t->effect.empty())
                effects.push_back(t->effect);
        }
    REQUIRE(triggers.size() == 2);
    CHECK(std::ranges::count(triggers, Trigger{TriggerKind::Call, named(project, K::Operation, "pay").id, {}}) == 1);
    CHECK(std::ranges::count(triggers, Trigger{TriggerKind::Time, {}, "1 day"}) == 1);
    CHECK(guards == Names{"total > 0", "else"});
    CHECK(effects == Names{"printInvoice()"});
}

TEST_CASE("sample: activity") {
    const XmiImportResult result = importXmi(readFixture("activity.xmi"));
    const Project& project = result.project;
    CHECK_MESSAGE(result.warnings.empty(), describe(result.warnings));
    const Element& clerk = named(project, K::ActivityPartition, "Clerk");
    CHECK(clerk.as<PartitionData>().represents == named(project, K::Actor, "Clerk").id);
    CHECK(clerk.as<PartitionData>().nodes == std::vector<ElementId>{named(project, K::Action, "Call customer").id});
    CHECK(named(project, K::ActivityPartition, "Shop").as<PartitionData>().nodes.size() == 7);
    CHECK(named(project, K::Action, "Call customer").as<ActionData>().body == "phone the customer");
    CHECK(named(project, K::CallOperationAction, "pay").as<ActionData>().operation ==
          named(project, K::Operation, "pay").id);
    CHECK(named(project, K::ActivityParameterNode, "order").as<ObjectNodeData>().parameter ==
          named(project, K::Parameter, "order").id);
}

TEST_CASE("sample: sequence diagram") {
    const XmiImportResult result = importXmi(readFixture("sequence.xmi"));
    const Project& project = result.project;
    CHECK_MESSAGE(result.warnings.empty(), describe(result.warnings));
    const Element& interaction = named(project, K::Interaction, "Add item");
    std::vector<K> order; // the order of the fragments is the order in time
    for (const ElementId id : interaction.children)
        if (const K kind = project.get(id).kind; kind != K::Property && kind != K::Lifeline && kind != K::Message)
            order.push_back(kind);
    CHECK(order == std::vector<K>{K::MessageOccurrence, K::MessageOccurrence, K::ExecutionSpecification,
                                  K::MessageOccurrence, K::MessageOccurrence, K::CombinedFragment});
    CHECK(named(project, K::Message, "addItem").as<MessageData>().arguments == Names{"1"});
    CHECK(named(project, K::Message, "Paid").as<MessageData>().sort == MessageSort::AsynchSignal);
}

TEST_CASE("the samples can be exported and imported again") {
    for (const char* name : {"class.xmi", "class-eclipse.xmi", "usecase.xmi", "state.xmi", "activity.xmi", "sequence.xmi"})
        for (const XmiVariant variant : {XmiVariant::OmgUml241, XmiVariant::EclipseUml2}) {
            CAPTURE(name);
            const Project first = importXmi(readFixture(name)).project;
            const XmiExportResult text = exportXmi(first, {variant});
            CHECK_MESSAGE(withoutModelioLimits(text.warnings).empty(), describe(text.warnings));
            const XmiImportResult second = importXmi(text.text);
            CHECK_MESSAGE(second.warnings.empty(), describe(second.warnings));
            checkSameStructure(first, second.project);
            for (const auto& [id, element] : first.elements())
                if (!element.externalId.empty())
                    CHECK(std::ranges::any_of(second.project.elements(), [&](const auto& other) {
                        return other.second.externalId == element.externalId;
                    }));
        }
}
