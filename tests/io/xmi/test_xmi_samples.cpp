#include "xmi_testing.h"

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

// Behaviour is imported by task O. Until then it has to be reported completely.

TEST_CASE("sample: use case diagram") {
    const XmiImportResult result = importXmi(readFixture("usecase.xmi"));
    CHECK(arguments(result.warnings, "import.unsupported", "name") ==
          Names{"Shopper", "Member", "Place order", "Pay", "Use coupon"});
    CHECK(count(result.warnings, "import.reference_skipped") == 2); // types of the association ends
    CHECK(result.warnings.size() == 7);
    CHECK(findNamed(result.project, K::Class, "Shop"));
}

TEST_CASE("sample: state machine") {
    const XmiImportResult result = importXmi(readFixture("state.xmi"));
    CHECK(arguments(result.warnings, "import.unsupported", "kind") == Names{"CallEvent", "TimeEvent", "StateMachine"});
    CHECK(arguments(result.warnings, "import.property_lost", "property") == Names{"classifierBehavior"});
    CHECK(result.warnings.size() == 4);
    CHECK(findNamed(result.project, K::Operation, "pay"));
}

TEST_CASE("sample: activity") {
    const XmiImportResult result = importXmi(readFixture("activity.xmi"));
    CHECK(arguments(result.warnings, "import.unsupported", "name") == Names{"Clerk", "Checkout"});
    CHECK(arguments(result.warnings, "import.unsupported", "count") == Names{"0", "21"});
    CHECK(result.warnings.size() == 2);
}

TEST_CASE("sample: sequence diagram") {
    const XmiImportResult result = importXmi(readFixture("sequence.xmi"));
    CHECK(arguments(result.warnings, "import.unsupported", "name") == Names{"Add item"});
    CHECK(result.warnings.size() == 1);
    CHECK(findNamed(result.project, K::Signal, "Paid"));
}

TEST_CASE("the samples can be exported and imported again") {
    for (const char* name : {"class.xmi", "class-eclipse.xmi", "usecase.xmi", "state.xmi", "activity.xmi", "sequence.xmi"})
        for (const XmiVariant variant : {XmiVariant::OmgUml241, XmiVariant::EclipseUml2}) {
            CAPTURE(name);
            const Project first = importXmi(readFixture(name)).project;
            const XmiExportResult text = exportXmi(first, {variant});
            CHECK_MESSAGE(text.warnings.empty(), describe(text.warnings));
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
