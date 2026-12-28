#include "xmi_testing.h"

#include "core/command/transaction.h"
#include "core/sample.h"

#include <pugixml.hpp>

#include <random>
#include <set>

using namespace kuml;
using namespace kuml::testing;
using K = ElementKind;

namespace {

constexpr XmiVariant kVariants[] = {XmiVariant::OmgUml241, XmiVariant::EclipseUml2};

ElementId primitive(const Project& project, const char* name) {
    return named(project, K::PrimitiveType, name).id;
}

// Exports and imports in both variants; nothing may change and nothing may be reported.
void checkRoundTrip(const Project& project) {
    for (const XmiVariant variant : kVariants) {
        CAPTURE(static_cast<int>(variant));
        const XmiExportResult first = exportXmi(project, {variant, false});
        CHECK_MESSAGE(first.warnings.empty(), describe(first.warnings));
        const XmiImportResult back = importXmi(first.text);
        CHECK_MESSAGE(back.warnings.empty(), describe(back.warnings));
        CHECK_FALSE(back.hasLayout);
        checkSameStructure(project, back.project);
        // The ids are kept, so a second export gives the same text.
        CHECK(exportXmi(back.project, {variant, false}).text == first.text);
    }
}

// One of everything, with every field set to something unusual at least once.
Project makeClassModel() {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    const ElementId root = project.root();
    tx.edit(root).name = "Everything & <more>";
    tx.edit(root).documentation = "Two lines\nof text";

    const ElementId package = tx.create(K::Package, root, "inner").id;
    const ElementId base = tx.create(K::Class, package, "Base").id;
    tx.edit(base).as<ClassifierData>().isAbstract = true;
    Element& derivedClass = tx.create(K::Class, root, "Őrült «név» \"x\"");
    const ElementId derived = derivedClass.id;
    derivedClass.stereotype = "entity";
    derivedClass.documentation = "  spaces around, a tab\tand CR LF\r\n ";
    derivedClass.visibility = Visibility::Package;
    derivedClass.as<ClassifierData>().isLeaf = true;
    const ElementId nested = tx.create(K::Class, derived, "Nested").id;
    const ElementId interface = tx.create(K::Interface, root, "Readable").id;
    const ElementId dataType = tx.create(K::DataType, package, "Money").id;
    const ElementId signal = tx.create(K::Signal, package, "Paid").id;
    const ElementId enumeration = tx.create(K::Enumeration, root, "Colour").id;
    tx.create(K::EnumerationLiteral, enumeration, "red");
    tx.create(K::EnumerationLiteral, enumeration, "green").documentation = "like grass";
    tx.create(K::PrimitiveType, root, "Date");
    tx.create(K::PrimitiveType, root, "String").documentation = "not the predefined one";

    // Operations and attributes mixed: their order must survive.
    Element& operation = tx.create(K::Operation, derived, "compute");
    operation.visibility = Visibility::Protected;
    operation.as<OperationData>() = {true, true, true, true};
    int direction = 0;
    for (const char* name : {"a", "b", "c", ""}) {
        Element& parameter = tx.create(K::Parameter, operation.id, name);
        auto& data = parameter.as<ParameterData>();
        data.direction = static_cast<ParameterDirection>(direction++);
        data.type = direction % 2 ? primitive(project, "Integer") : dataType;
        data.defaultValue = direction == 1 ? "42" : "";
        if (direction == 2)
            data.multiplicity = Multiplicity{0, 4294967295u};
    }
    Element& attribute = tx.create(K::Property, derived, "values");
    attribute.visibility = Visibility::Private;
    auto& values = attribute.as<PropertyData>();
    values.type = primitive(project, "Real");
    values.multiplicity = Multiplicity{2, std::nullopt};
    values.defaultValue = "  \"a\" < b\n";
    values.aggregation = Aggregation::Composite;
    values.isStatic = values.isReadOnly = values.isDerived = values.isOrdered = true;
    values.isUnique = false;
    tx.create(K::Property, derived, "untyped").as<PropertyData>().multiplicity = Multiplicity{1, 1};
    tx.create(K::Property, signal, "amount").as<PropertyData>().type = dataType;
    tx.create(K::Property, interface, "size").as<PropertyData>().type = primitive(project, "UnlimitedNatural");
    tx.create(K::Operation, dataType, "round");

    // Relationships owned by the package, by their source and by a third element.
    const auto relate = [&](K kind, ElementId owner, ElementId source, ElementId target) -> Element& {
        Element& relation = tx.create(kind, owner);
        relation.as<RelationshipData>() = {source, target};
        return relation;
    };
    relate(K::Generalization, root, derived, base);
    relate(K::Generalization, derived, derived, nested).stereotype = "weird";
    Element& unusual = relate(K::Generalization, package, base, nested);
    unusual.name = "named generalization";
    unusual.visibility = Visibility::Private;
    unusual.documentation = "documented too";
    relate(K::InterfaceRealization, root, derived, interface).name = "reads";
    relate(K::InterfaceRealization, base, base, interface);
    relate(K::Dependency, root, derived, signal);
    relate(K::Dependency, derived, package, primitive(project, "String")).name = "uses";

    // Associations with every kind of end.
    const auto associate = [&](const char* name, ElementId firstOwner, ElementId secondOwner, Navigability first,
                               Navigability second) {
        const ElementId association = tx.create(K::Association, root, name).id;
        const auto end = [&](ElementId owner, ElementId type, Navigability navigability) {
            Element& property = tx.create(K::Property, owner ? owner : association, std::string(name) + "End");
            auto& data = property.as<PropertyData>();
            data.type = type;
            data.association = association;
            data.navigability = navigability;
            return property.id;
        };
        const ElementId a = end(firstOwner, base, first);
        const ElementId b = end(secondOwner, derived, second);
        tx.edit(association).as<AssociationData>().memberEnds = {b, a}; // not in the order of the children
    };
    associate("plain", {}, {}, Navigability::Unspecified, Navigability::Navigable);
    associate("crossed", {}, {}, Navigability::NotNavigable, Navigability::Unspecified);
    associate("owned", derived, base, Navigability::Navigable, Navigability::Navigable);
    associate("odd", derived, {}, Navigability::Unspecified, Navigability::NotNavigable);
    tx.edit(named(project, K::Association, "plain").id).as<AssociationData>().isDerived = true;

    Element& comment = tx.create(K::Comment, root);
    comment.as<CommentData>() = {"Text with\n  indentation & <tags>", {derived, primitive(project, "Boolean"), base}};
    comment.stereotype = "todo";
    tx.create(K::Comment, derived).as<CommentData>() = {" ", {derived}};
    tx.create(K::Comment, package, "named comment");

    tx.commit(stack, "edit.create_sample");
    return project;
}

} // namespace

TEST_CASE("a class model survives export and import in both variants") { checkRoundTrip(makeClassModel()); }

TEST_CASE("an empty project survives export and import") { checkRoundTrip(Project::create()); }

TEST_CASE("deleted and changed predefined types stay as they are") {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    tx.eraseSubtree(primitive(project, "Real"));
    tx.edit(primitive(project, "Integer")).name = "Whole number";
    const ElementId general = tx.create(K::DataType, project.root(), "Text").id;
    const ElementId string = primitive(project, "String");
    tx.create(K::Generalization, project.root()).as<RelationshipData>() = {string, general};
    tx.commit(stack, "edit.create");

    const XmiImportResult back = importXmi(exportXmi(project, {}).text);
    CHECK_MESSAGE(back.warnings.empty(), describe(back.warnings));
    CHECK(back.project.elements().size() == project.elements().size());
    CHECK_FALSE(findNamed(back.project, K::PrimitiveType, "Real"));
    CHECK(findNamed(back.project, K::PrimitiveType, "Whole number"));
    const Element& generalization = named(back.project, K::Generalization, "");
    CHECK(generalization.owner == back.project.root());
    CHECK(back.project.get(generalization.as<RelationshipData>().source).name == "String");
}

TEST_CASE("random class models survive export and import") {
    std::mt19937 random(20261228);
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    const std::string names[] = {"", "a", "A b", "ű", "<&>\"'", "x\ny", "1", " ", "String", "日本"};
    for (int round = 0; round < 40; ++round) {
        CAPTURE(round);
        Project project = Project::create();
        CommandStack stack;
        Transaction tx(project);
        std::vector<ElementId> packages{project.root()}, classes, interfaces, types, all;
        for (const ElementId id : project.get(project.root()).children)
            types.push_back(id);
        const auto pick = [&](const std::vector<ElementId>& from) { return from[below(from.size())]; };
        const auto name = [&] { return names[below(std::size(names))]; };
        const auto multiplicity = [&]() -> std::optional<Multiplicity> {
            if (below(2))
                return std::nullopt;
            return Multiplicity{static_cast<std::uint32_t>(below(3)),
                                below(2) ? std::optional<std::uint32_t>() : static_cast<std::uint32_t>(below(9))};
        };
        packages.push_back(tx.create(K::Package, project.root(), "p").id);
        classes.push_back(tx.create(K::Class, project.root(), "C").id);
        interfaces.push_back(tx.create(K::Interface, project.root(), "I").id);
        for (int i = 0; i < 60; ++i) {
            ElementId id;
            switch (below(10)) {
            case 0: packages.push_back(id = tx.create(K::Package, pick(packages), name()).id); break;
            case 1:
            case 2:
                classes.push_back(id = tx.create(K::Class, below(3) ? pick(packages) : pick(classes), name()).id);
                types.push_back(id);
                break;
            case 3: interfaces.push_back(id = tx.create(K::Interface, pick(packages), name()).id); break;
            case 4: {
                Element& p = tx.create(K::Property, below(4) ? pick(classes) : pick(interfaces), name());
                id = p.id;
                auto& data = p.as<PropertyData>();
                data.type = below(5) ? pick(types) : ElementId{};
                data.multiplicity = multiplicity();
                data.defaultValue = name();
                data.isStatic = below(2);
                break;
            }
            case 5: {
                id = tx.create(K::Operation, below(4) ? pick(classes) : pick(interfaces), name()).id;
                for (std::size_t n = below(3); n > 0; --n) {
                    auto& data = tx.create(K::Parameter, id, name()).as<ParameterData>();
                    data.type = pick(types);
                    data.multiplicity = multiplicity();
                    data.direction = static_cast<ParameterDirection>(below(4));
                }
                break;
            }
            case 6: {
                Element& g = tx.create(K::Generalization, below(2) ? pick(packages) : pick(classes));
                id = g.id;
                g.as<RelationshipData>() = {pick(classes), pick(classes)};
                break;
            }
            case 7: {
                const bool realization = below(2);
                Element& r = tx.create(realization ? K::InterfaceRealization : K::Dependency,
                                       below(2) ? pick(packages) : pick(classes), name());
                id = r.id;
                r.as<RelationshipData>() = {pick(classes), pick(interfaces)};
                break;
            }
            case 8: {
                id = tx.create(K::Association, pick(packages), name()).id;
                std::array<ElementId, 2> ends;
                for (ElementId& end : ends) {
                    Element& p = tx.create(K::Property, below(2) ? id : pick(classes), name());
                    end = p.id;
                    auto& data = p.as<PropertyData>();
                    data.association = id;
                    data.type = pick(classes);
                    data.navigability = static_cast<Navigability>(below(3));
                    data.aggregation = static_cast<Aggregation>(below(3));
                }
                tx.edit(id).as<AssociationData>().memberEnds = ends;
                break;
            }
            default: {
                Element& c = tx.create(K::Comment, below(2) || all.empty() ? pick(packages) : pick(all));
                id = c.id;
                c.as<CommentData>().body = name();
                for (std::size_t n = below(3); n > 0 && !all.empty(); --n)
                    c.as<CommentData>().annotatedElements.push_back(pick(all));
            }
            }
            Element& element = tx.edit(id);
            element.visibility = static_cast<Visibility>(below(4));
            if (!below(4))
                element.stereotype = name();
            if (!below(4))
                element.documentation = name();
            if (!below(4)) // ids of another tool, also ones that look like ours
                element.externalId = below(2) ? "_k" + std::to_string(id.value + 1) : "EAID-" + std::to_string(id.value);
            all.push_back(id);
        }
        // Two elements must not have the same external id.
        std::set<std::string> used;
        for (const ElementId id : all)
            if (!project.get(id).externalId.empty() && !used.insert(project.get(id).externalId).second)
                tx.edit(id).externalId.clear();
        tx.commit(stack, "edit.create");
        checkRoundTrip(project);
    }
}

TEST_CASE("imported ids are kept, bad and doubled ones are replaced") {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    tx.create(K::Class, project.root(), "Kept").externalId = "_Zx-1.2";
    tx.create(K::Class, project.root(), "Twin").externalId = "_Zx-1.2";
    tx.create(K::Class, project.root(), "Spaced").externalId = "a b";
    tx.commit(stack, "edit.create");
    const XmiExportResult result = exportXmi(project, {});
    CHECK(arguments(result.warnings, "export.id_changed", "name") == std::vector<std::string>{"Twin", "Spaced"});
    const Project back = importXmi(result.text).project;
    CHECK(named(back, K::Class, "Kept").externalId == "_Zx-1.2");
    CHECK(named(back, K::Class, "Twin").externalId != "_Zx-1.2");
    checkSameStructure(project, back);
}

TEST_CASE("everything that is not exported is reported") {
    const Project project = makeSampleProject();
    const XmiExportResult result = exportXmi(project, {});
    CHECK(arguments(result.warnings, "export.unsupported", "name") ==
          std::vector<std::string>{"Shopper", "Place order", "Checkout", "Add item", "Order lifecycle"});
    CHECK(count(result.warnings, "export.layout_skipped") == 1);
    CHECK(count(exportXmi(project, {XmiVariant::OmgUml241, false}).warnings, "export.layout_skipped") == 0);

    // The skipped elements and those that were exported add up to the whole model.
    std::size_t skipped = 0;
    for (const std::string& nested : arguments(result.warnings, "export.unsupported", "count"))
        skipped += 1 + std::stoul(nested);
    const XmiImportResult back = importXmi(result.text);
    CHECK_MESSAGE(back.warnings.empty(), describe(back.warnings));
    CHECK(back.project.elements().size() + skipped == project.elements().size());
}

TEST_CASE("the exporter copes with inconsistent models") {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    const ElementId root = project.root();
    const ElementId cls = tx.create(K::Class, root, "C").id;
    const ElementId actor = tx.create(K::Actor, root, "Actor").id;
    tx.create(K::Generalization, root).as<RelationshipData>() = {ElementId{777}, cls};
    tx.create(K::Generalization, root).as<RelationshipData>() = {root, cls};
    tx.create(K::Generalization, root).as<RelationshipData>() = {cls, ElementId{777}};
    tx.create(K::Dependency, cls).as<RelationshipData>() = {actor, cls};
    tx.create(K::Operation, root, "lost"); // not inside a classifier
    tx.create(K::Association, root, "open");
    tx.create(K::Comment, root).as<CommentData>() = {std::string("bad \x01 \xFF text"), {actor, ElementId{777}}};
    ElementId deep = root;
    for (int i = 0; i < 2000; ++i)
        deep = tx.create(K::Package, deep, "deep").id;
    tx.commit(stack, "edit.create");

    const XmiExportResult result = exportXmi(project, {});
    CHECK(count(result.warnings, "export.no_source") == 2);
    CHECK(count(result.warnings, "export.wrong_owner") == 1);
    CHECK(count(result.warnings, "export.too_deep") == 1);
    CHECK(count(result.warnings, "export.association_ends") == 1);
    CHECK(count(result.warnings, "export.text_repaired") == 1);
    CHECK(count(result.warnings, "export.reference_lost") == 4);
    const XmiImportResult back = importXmi(result.text);
    CHECK(named(back.project, K::Comment, "").as<CommentData>().body == "bad \xEF\xBF\xBD \xEF\xBF\xBD text");
}

TEST_CASE("the document frame follows the variant") {
    const Project project = Project::create();
    pugi::xml_document omg;
    REQUIRE(omg.load_string(exportXmi(project, {XmiVariant::OmgUml241}).text.c_str()));
    CHECK(std::string(omg.document_element().name()) == "xmi:XMI");
    CHECK(std::string(omg.document_element().attribute("xmlns:uml").value()) ==
          "http://www.omg.org/spec/UML/20110701");
    CHECK(omg.document_element().child("uml:Model"));

    pugi::xml_document eclipse;
    REQUIRE(eclipse.load_string(exportXmi(project, {XmiVariant::EclipseUml2}).text.c_str()));
    CHECK(std::string(eclipse.document_element().name()) == "uml:Model");
    CHECK(std::string(eclipse.document_element().attribute("xmlns:uml").value()) ==
          "http://www.eclipse.org/uml2/5.0.0/UML");
}
