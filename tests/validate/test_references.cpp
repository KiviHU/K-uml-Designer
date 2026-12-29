#include "core/sample.h"
#include "fix_check.h"
#include "validate/rule.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>

using namespace kuml;

namespace {

using K = ElementKind;

const ElementId kMissing{987654};

std::vector<Diagnostic> check(const Project& project) {
    RuleRegistry registry;
    registerCommonRules(registry);
    return validate(project, registry, {});
}

void checkTranslated(const std::string& key) {
    CAPTURE(key);
    const std::string prefix = "rule_common.";
    REQUIRE(key.starts_with(prefix));
    for (const char* language : {"en", "de", "hu"}) {
        std::ifstream in(std::string(KUML_ASSETS_DIR) + "/lang/" + language + "/rule_common.json", std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        CHECK(text.find('"' + key.substr(prefix.size()) + "\":") != std::string::npos);
    }
}

struct Field {
    const char* name;
    K kind;
    std::function<void(Element&, ElementId)> set;
};

template <class T, class Member>
Field field(const char* name, K kind, Member T::*member) {
    return {name, kind, [member](Element& e, ElementId id) {
                if constexpr (std::is_same_v<Member, ElementId>)
                    e.as<T>().*member = id;
                else
                    (e.as<T>().*member).push_back(id);
            }};
}

// Written out by hand from element.h, independent of the rule.
std::vector<Field> allFields() {
    std::vector<Field> fields{
        field("annotatedElement", K::Comment, &CommentData::annotatedElements),
        field("type", K::Property, &PropertyData::type),
        field("association", K::Property, &PropertyData::association),
        field("type", K::Parameter, &ParameterData::type),
        {"memberEnd", K::Association, [](Element& e, ElementId id) { e.as<AssociationData>().memberEnds[0] = id; }},
        {"memberEnd", K::Association, [](Element& e, ElementId id) { e.as<AssociationData>().memberEnds[1] = id; }},
        field("subject", K::UseCase, &UseCaseData::subjects),
        field("source", K::Extend, &ExtendData::source),
        field("target", K::Extend, &ExtendData::target),
        field("extensionLocation", K::Extend, &ExtendData::extensionPoints),
        field("submachine", K::State, &StateData::submachine),
        field("source", K::Transition, &TransitionData::source),
        field("target", K::Transition, &TransitionData::target),
        {"trigger", K::Transition,
         [](Element& e, ElementId id) { e.as<TransitionData>().triggers = {{}, {TriggerKind::Signal, id, "kept"}}; }},
        field("operation", K::CallOperationAction, &ActionData::operation),
        field("represents", K::ActivityPartition, &PartitionData::represents),
        field("node", K::ActivityPartition, &PartitionData::nodes),
        field("represents", K::Lifeline, &LifelineData::represents),
        field("sendEvent", K::Message, &MessageData::sendEvent),
        field("receiveEvent", K::Message, &MessageData::receiveEvent),
        field("signature", K::Message, &MessageData::signature),
        field("replyTo", K::Message, &MessageData::replyTo),
        field("covered", K::ExecutionSpecification, &ExecutionData::covered),
        field("start", K::ExecutionSpecification, &ExecutionData::start),
        field("finish", K::ExecutionSpecification, &ExecutionData::finish),
        field("covered", K::CombinedFragment, &CombinedFragmentData::covered),
        field("refersTo", K::InteractionUse, &InteractionUseData::refersTo),
        field("covered", K::InteractionUse, &InteractionUseData::covered),
    };
    for (const K kind : {K::Generalization, K::InterfaceRealization, K::Dependency, K::Include}) {
        fields.push_back(field("source", kind, &RelationshipData::source));
        fields.push_back(field("target", kind, &RelationshipData::target));
    }
    for (const K kind : {K::StateMachine, K::Activity, K::Interaction}) {
        fields.push_back(field("context", kind, &BehaviorData::context));
        fields.push_back(field("specification", kind, &BehaviorData::specifies));
    }
    for (const K kind : {K::ObjectNode, K::ActivityParameterNode}) {
        fields.push_back(field("type", kind, &ObjectNodeData::type));
        fields.push_back(field("parameter", kind, &ObjectNodeData::parameter));
    }
    for (const K kind : {K::ControlFlow, K::ObjectFlow}) {
        fields.push_back(field("source", kind, &ActivityEdgeData::source));
        fields.push_back(field("target", kind, &ActivityEdgeData::target));
    }
    for (const K kind : {K::MessageOccurrence, K::DestructionOccurrence}) {
        fields.push_back(field("covered", kind, &OccurrenceData::covered));
        fields.push_back(field("message", kind, &OccurrenceData::message));
    }
    return fields;
}

} // namespace

TEST_CASE("REF-01 is part of the application and accepts correct projects") {
    const RuleRegistry registry = RuleRegistry::createDefault();
    CHECK(std::any_of(registry.rules().begin(), registry.rules().end(),
                      [](const auto& rule) { return rule->id() == "REF-01"; }));
    CHECK(check(Project::create()).empty());
    CHECK(check(makeSampleProject()).empty());
    checkTranslated("rule_common.REF-01.title");
    checkTranslated("rule_common.rule_failed");
}

TEST_CASE("REF-01 finds and clears every reference field") {
    for (const Field& f : allFields()) {
        CAPTURE(f.name);
        CAPTURE(kindName(f.kind));
        Project project = Project::create();
        CommandStack stack;
        ElementId id;
        {
            Transaction tx(project);
            id = tx.create(f.kind, project.root(), "Tétel").id;
            tx.commit(stack, "test");
        }
        CHECK(check(project).empty()); // empty references are fine
        const auto set = [&](ElementId target) {
            Transaction tx(project);
            f.set(tx.edit(id), target);
            tx.commit(stack, "test");
        };
        set(project.root());
        CHECK(check(project).empty());
        const Element valid = project.get(id);
        set(kMissing);

        const std::vector<Diagnostic> found = check(project);
        REQUIRE(found.size() == 1);
        CHECK(found[0].ruleId == "REF-01");
        CHECK(found[0].severity == Severity::Error);
        CHECK(found[0].elements == std::vector<ElementId>{id});
        CHECK(found[0].messageKey == std::string("rule_common.REF-01.reference.") + f.name);
        CHECK(found[0].args == std::vector<std::pair<std::string, std::string>>{{"element", "Tétel"}});
        checkTranslated(found[0].messageKey);

        REQUIRE(found[0].fix);
        test::Builder copy{project, {}};
        test::checkFix(copy, found[0]);
        Transaction tx(project);
        found[0].fix(tx);
        found[0].fix(tx); // a second time does nothing
        CHECK(tx.commit(stack, "test"));
        CHECK(check(project).empty());
        if (f.kind == K::Transition && std::string(f.name) == "trigger")
            CHECK(project.get(id).as<TransitionData>().triggers[1].expression == "kept");
        // A list keeps its other entries.
        if (f.kind == K::UseCase)
            CHECK(project.get(id) == valid);
    }
}

TEST_CASE("equal references in one field are one problem, different ones are not") {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    tx.create(K::Comment, project.root()).as<CommentData>().annotatedElements = {kMissing, kMissing, ElementId{987655}};
    tx.commit(stack, "test");
    const std::vector<Diagnostic> found = check(project);
    REQUIRE(found.size() == 2);
    CHECK(found[0].args[0].second.starts_with("#")); // unnamed
    Transaction fixes(project);
    for (const Diagnostic& d : found)
        d.fix(fixes);
    fixes.commit(stack, "test");
    CHECK(check(project).empty());
}

TEST_CASE("REF-01 finds and removes views of missing elements") {
    Project project = makeSampleProject();
    CommandStack stack;
    const auto classes = std::find_if(project.diagrams().begin(), project.diagrams().end(),
                                      [](const auto& entry) { return entry.second.kind == DiagramKind::Class; });
    const DiagramId diagram = classes->first;
    const ViewId node = classes->second.nodes.begin()->first;
    const ViewId edge = classes->second.edges.begin()->first;

    SUBCASE("node, with its lines and children") {
        ViewId child;
        {
            Transaction tx(project);
            child = tx.addNode(diagram, project.root(), {}, node).id;
            tx.edit(diagram).nodes.at(node).element = kMissing;
            tx.commit(stack, "test");
        }
        const std::vector<Diagnostic> found = check(project);
        REQUIRE(found.size() == 1);
        CHECK(found[0].messageKey == "rule_common.REF-01.node_view");
        CHECK(found[0].args[0].second == "Classes");
        checkTranslated(found[0].messageKey);
        test::Builder copy{project, {}};
        test::checkFix(copy, found[0]);
        Transaction tx(project);
        found[0].fix(tx);
        tx.commit(stack, "test");
        CHECK_FALSE(project.get(diagram).nodes.contains(node));
        CHECK_FALSE(project.get(diagram).edges.contains(edge));
        CHECK_FALSE(project.get(diagram).nodes.at(child).parent);
    }
    SUBCASE("line") {
        {
            Transaction tx(project);
            tx.edit(diagram).edges.at(edge).element = kMissing;
            tx.commit(stack, "test");
        }
        const std::vector<Diagnostic> found = check(project);
        REQUIRE(found.size() == 1);
        CHECK(found[0].messageKey == "rule_common.REF-01.edge_view");
        checkTranslated(found[0].messageKey);
        test::Builder copy{project, {}};
        test::checkFix(copy, found[0]);
        Transaction tx(project);
        found[0].fix(tx);
        tx.commit(stack, "test");
        CHECK_FALSE(project.get(diagram).edges.contains(edge));
        CHECK(project.get(diagram).nodes.contains(node));
    }
    SUBCASE("context of a diagram, without a fix") {
        {
            Transaction tx(project);
            tx.edit(diagram).context = kMissing;
            tx.commit(stack, "test");
        }
        const std::vector<Diagnostic> found = check(project);
        REQUIRE(found.size() == 1);
        CHECK(found[0].messageKey == "rule_common.REF-01.diagram_context");
        CHECK_FALSE(found[0].fix);
        checkTranslated(found[0].messageKey);
        return;
    }
    CHECK(check(project).empty());
}

TEST_CASE("a fix does nothing once the element is back") {
    Project project = makeSampleProject();
    CommandStack stack;
    const auto order = std::find_if(project.elements().begin(), project.elements().end(),
                                    [](const auto& entry) { return entry.second.name == "Order"; });
    const Project before = project;
    {
        Transaction tx(project);
        tx.eraseSubtree(order->first);
        tx.commit(stack, "test");
    }
    const std::vector<Diagnostic> found = check(project);
    CHECK_FALSE(found.empty());
    stack.undo(project);
    Transaction tx(project);
    for (const Diagnostic& d : found)
        if (d.fix)
            d.fix(tx);
    CHECK_FALSE(tx.commit(stack, "test"));
    CHECK(project == before);
}

TEST_CASE("whatever is deleted from the sample, the fixes repair it") {
    const Project sample = makeSampleProject();
    for (const auto& [id, element] : sample.elements()) {
        if (id == sample.root())
            continue;
        CAPTURE(element.name);
        Project project = sample;
        CommandStack stack;
        Transaction tx(project);
        tx.eraseSubtree(id);
        for (const Diagnostic& d : check(project))
            if (d.fix)
                d.fix(tx);
        const std::vector<Diagnostic> left = check(project);
        CHECK(std::all_of(left.begin(), left.end(), [](const Diagnostic& d) {
            return d.messageKey == "rule_common.REF-01.diagram_context";
        }));
    }
}
