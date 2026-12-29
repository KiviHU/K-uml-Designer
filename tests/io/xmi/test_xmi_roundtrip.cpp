#include "xmi_testing.h"

#include "core/command/transaction.h"
#include "core/sample.h"
#include "io/kuml/kuml_file.h"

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

// Export and import with the layout: not a single bit may differ.
void checkIdentical(const Project& project) {
    for (const XmiVariant variant : kVariants) {
        CAPTURE(static_cast<int>(variant));
        const XmiExportResult first = exportXmi(project, {variant});
        CHECK_MESSAGE(withoutModelioLimits(first.warnings).empty(), describe(first.warnings));
        const XmiImportResult back = importXmi(first.text);
        CHECK_MESSAGE(back.warnings.empty(), describe(back.warnings));
        CHECK(back.hasLayout);
        const std::string expected = toKuml(project);
        const std::string actual = toKuml(back.project);
        if (expected != actual) { // show the first difference
            const auto [a, b] = std::ranges::mismatch(expected, actual);
            const auto at = static_cast<std::size_t>(a - expected.begin());
            const std::size_t from = at < 300 ? 0 : at - 300;
            INFO(expected.substr(from, 500));
            INFO(actual.substr(from, 500));
            FAIL_CHECK("the projects differ");
        }
        CHECK(back.project == project);
        CHECK(exportXmi(back.project, {variant}).text == first.text);
    }
}

// Every kind of element where UML allows it, with random field values, plus
// diagrams with arbitrary views of them.
Project makeRandomModel(std::mt19937& random) {
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    const std::string texts[] = {"", "a", "A b", "ű", "<&>\"'", "x\ny", "1", " ", "else", "日本", "  t\t\r\n "};
    const auto text = [&] { return texts[below(std::size(texts))]; };

    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    const ElementId root = project.root();
    std::map<K, std::vector<ElementId>> made;
    made[K::Package].push_back(root);
    for (const ElementId id : project.get(root).children)
        made[K::PrimitiveType].push_back(id);

    const auto any = [&](std::initializer_list<K> kinds) {
        std::vector<ElementId> all;
        for (const K kind : kinds)
            all.insert(all.end(), made[kind].begin(), made[kind].end());
        return all.empty() ? ElementId{} : all[below(all.size())];
    };
    const auto maybe = [&](std::initializer_list<K> kinds) { return below(4) ? any(kinds) : ElementId{}; };
    const auto several = [&](std::initializer_list<K> kinds) {
        std::vector<ElementId> result;
        for (std::size_t n = below(3); n > 0; --n)
            if (const ElementId id = any(kinds))
                result.push_back(id);
        return result;
    };
    const auto add = [&](K kind, ElementId owner) {
        const ElementId id = tx.create(kind, owner, text()).id;
        made[kind].push_back(id);
        return id;
    };
    const auto vertices = {K::State, K::FinalState, K::Pseudostate};
    const auto nodes = {K::Action,        K::CallOperationAction, K::ObjectNode, K::ActivityParameterNode,
                        K::InitialNode,   K::ActivityFinalNode,   K::FlowFinalNode, K::DecisionNode,
                        K::MergeNode,     K::ForkNode,            K::JoinNode};
    const auto occurrences = {K::MessageOccurrence, K::DestructionOccurrence};

    for (int i = 0; i < 3; ++i) {
        add(K::Package, any({K::Package}));
        const ElementId cls = add(K::Class, any({K::Package}));
        add(K::Operation, cls);
        add(K::Signal, any({K::Package}));
        add(K::Actor, any({K::Package, K::Class}));
        const ElementId useCase = add(K::UseCase, any({K::Package, K::Class}));
        add(K::ExtensionPoint, useCase);
    }
    for (int i = 0; i < 8; ++i)
        tx.edit(any({K::UseCase})).as<UseCaseData>().subjects = several({K::Class, K::Actor});
    for (int i = 0; i < 4; ++i) {
        const ElementId owner = below(2) ? any({K::Package}) : any({K::UseCase});
        const ElementId include = add(K::Include, below(2) ? owner : any({K::UseCase}));
        tx.edit(include).as<RelationshipData>() = {any({K::UseCase}), any({K::UseCase})};
        if (project.get(include).owner != project.get(include).as<RelationshipData>().source &&
            project.get(project.get(include).owner).kind == K::UseCase)
            tx.edit(include).as<RelationshipData>().source = project.get(include).owner;
        const ElementId source = any({K::UseCase});
        const ElementId extend = add(K::Extend, source);
        tx.edit(extend).as<ExtendData>() = {source, any({K::UseCase}), text(), several({K::ExtensionPoint})};
    }

    const auto behavior = [&](K kind) {
        const ElementId id = add(kind, any({K::Package, K::Class, K::Actor, K::UseCase}));
        auto& data = tx.edit(id).as<BehaviorData>();
        data.context = below(2) ? maybe({K::Class}) : ElementId{};
        data.specifies = maybe({K::Operation, K::UseCase});
        return id;
    };

    for (int m = 0; m < 2; ++m) {
        const ElementId machine = behavior(K::StateMachine);
        std::vector<ElementId> regions{add(K::Region, machine)};
        for (int i = 0; i < 20; ++i) {
            const ElementId region = regions[below(regions.size())];
            switch (below(6)) {
            case 0: {
                const ElementId state = add(K::State, region);
                tx.edit(state).as<StateData>() = {text(), text(), text(), maybe({K::StateMachine})};
                if (!below(3))
                    regions.push_back(add(K::Region, state));
                if (!below(3))
                    tx.edit(add(K::Pseudostate, state)).as<PseudostateData>().kind = PseudostateKind::EntryPoint;
                break;
            }
            case 1: add(K::FinalState, region); break;
            case 2:
                tx.edit(add(K::Pseudostate, below(5) ? region : machine)).as<PseudostateData>().kind =
                    static_cast<PseudostateKind>(below(10));
                break;
            default: {
                const ElementId id = add(K::Transition, region);
                auto data = TransitionData{maybe(vertices), maybe(vertices), {}, text(), text(),
                                           static_cast<TransitionKind>(below(3))};
                for (std::size_t n = below(3); n > 0; --n) {
                    const auto kind = static_cast<TriggerKind>(below(5));
                    ElementId event;
                    if (kind == TriggerKind::Call)
                        event = maybe({K::Operation});
                    else if (kind == TriggerKind::Signal)
                        event = maybe({K::Signal});
                    else if (!below(5))
                        event = any({K::Class});
                    data.triggers.push_back({kind, event, below(2) ? text() : std::string()});
                }
                tx.edit(id).as<TransitionData>() = data;
            }
            }
        }
    }

    for (int a = 0; a < 2; ++a) {
        const ElementId activity = behavior(K::Activity);
        add(K::Parameter, activity);
        std::vector<ElementId> partitions{add(K::ActivityPartition, activity)};
        for (int i = 0; i < 24; ++i) {
            const std::vector<K> kinds(nodes);
            const K kind = kinds[below(kinds.size())];
            const ElementId id = add(kind, activity);
            if (kind == K::Action || kind == K::CallOperationAction)
                tx.edit(id).as<ActionData>() = {text(), maybe({K::Operation})};
            if (kind == K::ObjectNode || kind == K::ActivityParameterNode)
                tx.edit(id).as<ObjectNodeData>() = {maybe({K::Class, K::PrimitiveType}), maybe({K::Parameter})};
            if (!below(5))
                partitions.push_back(add(K::ActivityPartition, below(2) ? activity : partitions[below(partitions.size())]));
            const ElementId flow = add(below(2) ? K::ControlFlow : K::ObjectFlow, activity);
            tx.edit(flow).as<ActivityEdgeData>() = {maybe(nodes), maybe(nodes), text(), text()};
        }
        for (const ElementId partition : partitions)
            tx.edit(partition).as<PartitionData>() = {maybe({K::Class, K::Actor, K::Property}), several(nodes)};
    }

    for (int n = 0; n < 2; ++n) {
        const ElementId interaction = behavior(K::Interaction);
        std::vector<ElementId> places{interaction};
        for (int i = 0; i < 3; ++i) {
            const ElementId property = add(K::Property, interaction);
            tx.edit(property).as<PropertyData>().type = maybe({K::Class});
            const ElementId lifeline = add(K::Lifeline, interaction);
            tx.edit(lifeline).as<LifelineData>() = {property, text()};
        }
        for (int i = 0; i < 24; ++i) {
            const ElementId place = places[below(places.size())];
            switch (below(6)) {
            case 0: {
                const ElementId fragment = add(K::CombinedFragment, place);
                tx.edit(fragment).as<CombinedFragmentData>() = {static_cast<InteractionOperator>(below(5)),
                                                               several({K::Lifeline})};
                for (std::size_t k = 1 + below(2); k > 0; --k) {
                    const ElementId operand = add(K::InteractionOperand, fragment);
                    tx.edit(operand).as<OperandData>() = {text(), text(), text()};
                    places.push_back(operand);
                }
                break;
            }
            case 1: {
                const ElementId use = add(K::InteractionUse, place);
                tx.edit(use).as<InteractionUseData>() = {maybe({K::Interaction}), several({K::Lifeline})};
                break;
            }
            case 2: {
                const ElementId execution = add(K::ExecutionSpecification, place);
                tx.edit(execution).as<ExecutionData>() = {maybe({K::Lifeline}), maybe(occurrences), maybe(occurrences)};
                break;
            }
            default: {
                const ElementId message = add(K::Message, interaction);
                const ElementId send = add(K::MessageOccurrence, place);
                const ElementId receive =
                    add(below(5) ? K::MessageOccurrence : K::DestructionOccurrence, place);
                tx.edit(send).as<OccurrenceData>() = {maybe({K::Lifeline}), message};
                tx.edit(receive).as<OccurrenceData>() = {maybe({K::Lifeline}), message};
                MessageData data{static_cast<MessageSort>(below(6)), below(5) ? send : ElementId{},
                                 below(5) ? receive : ElementId{}, maybe({K::Operation, K::Signal}),
                                 maybe({K::Message}), {}};
                for (std::size_t k = below(3); k > 0; --k)
                    data.arguments.push_back(text());
                tx.edit(message).as<MessageData>() = data;
            }
            }
        }
    }

    // Common fields, and ids of other tools.
    for (const auto& [kind, list] : made)
        for (const ElementId id : list) {
            if (kind == K::PrimitiveType || below(4))
                continue;
            Element& element = tx.edit(id);
            element.visibility = static_cast<Visibility>(below(4));
            element.stereotype = text();
            element.documentation = text();
            if (below(2))
                element.externalId = "EAID-" + std::to_string(id.value);
        }

    // Diagrams of every kind, with nodes inside each other, bends and moved labels.
    std::vector<ElementId> elements;
    for (const auto& [id, element] : project.elements())
        elements.push_back(id);
    const auto number = [&] { return static_cast<float>(random() % 2000000) / 997.0f - 500.0f; };
    for (int d = 0; d < 5; ++d) {
        const DiagramId diagram =
            tx.createDiagram(static_cast<DiagramKind>(d), elements[below(elements.size())], text()).id;
        std::vector<ViewId> views;
        for (int i = 0; i < 8; ++i) {
            const ViewId parent = !views.empty() && !below(3) ? views[below(views.size())] : ViewId{};
            NodeView& node = tx.addNode(diagram, elements[below(elements.size())],
                                        {{number(), number()}, {number(), number()}}, parent);
            node.autoSize = below(2);
            views.push_back(node.id);
        }
        for (int i = 0; i < 8; ++i) {
            EdgeView& edge = tx.addEdge(diagram, below(4) ? elements[below(elements.size())] : ElementId{},
                                        below(6) ? views[below(views.size())] : ViewId{}, views[below(views.size())]);
            edge.style = below(2) ? RouteStyle::Free : RouteStyle::Orthogonal;
            for (std::size_t k = below(3); k > 0; --k)
                edge.bends.push_back({number(), number()});
            if (below(2))
                edge.labels = {{static_cast<LabelRole>(below(8)), 0.25f, {number(), number()}}};
        }
    }
    tx.commit(stack, "edit.create");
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
    CHECK(count(result.warnings, "export.reference_lost") == 2);
    const XmiImportResult back = importXmi(result.text);
    CHECK(named(back.project, K::Comment, "").as<CommentData>().body == "bad \xEF\xBF\xBD \xEF\xBF\xBD text");
}

TEST_CASE("the sample project comes back identical, diagrams included") {
    const Project project = makeSampleProject();
    checkIdentical(project);
    for (const XmiVariant variant : kVariants) { // without the layout the model still survives
        const XmiExportResult result = exportXmi(project, {variant, false});
        const XmiImportResult back = importXmi(result.text);
        CHECK_MESSAGE(back.warnings.empty(), describe(back.warnings));
        CHECK_FALSE(back.hasLayout);
        CHECK(back.project.diagrams().empty());
        checkSameStructure(project, back.project);
    }
}

TEST_CASE("views of elements that another tool removed are left out") {
    const Project project = makeSampleProject();
    pugi::xml_document file;
    REQUIRE(file.load_string(exportXmi(project, {}).text.c_str()));
    const pugi::xml_node actor =
        file.select_node("//packagedElement[@name='Shopper']").node();
    REQUIRE(actor);
    actor.parent().remove_child(actor);
    std::ostringstream text;
    file.save(text);
    const XmiImportResult back = importXmi(text.str());
    CHECK(back.hasLayout);
    CHECK(count(back.warnings, "import.layout_partial") == 1);
    CHECK(back.project.diagrams().size() == project.diagrams().size());
}

TEST_CASE("models with every kind of element come back identical") {
    std::mt19937 random(20261229);
    for (int round = 0; round < 40; ++round) {
        CAPTURE(round);
        checkIdentical(makeRandomModel(random));
    }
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
