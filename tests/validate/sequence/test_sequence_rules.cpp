#include "../../core/builder.h"
#include "core/command/model_edits.h"
#include "validate/rule.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <random>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

struct Model : Builder {
    RuleRegistry rules;
    ElementId client = cls("Client"), server = cls("Server");
    ElementId open = op(server, "open"), secret = op(server, "secret", Visibility::Private);
    ElementId interaction = add(K::Interaction, root(), "Main");
    ElementId a = line("a", client), b = line("b", server);

    Model() { registerSequenceRules(rules); }

    ElementId line(const std::string& name, ElementId classifier) {
        const ElementId id = add(K::Lifeline, interaction, name);
        if (classifier)
            change([&](Transaction& tx) {
                setLifelineClass(tx, id, classifier);
                return true;
            });
        return id;
    }
    ElementId event(ElementId on, ElementId message = {}, ElementId owner = {}, K kind = K::MessageOccurrence) {
        return add(kind, owner ? owner : interaction, {}, OccurrenceData{on, message});
    }
    ElementId message(MessageSort sort, ElementId from, ElementId to, ElementId signature = {}) {
        return change([&](Transaction& tx) {
            const Element* named = tx.project().find(signature);
            const ElementId id = tx.create(K::Message, interaction, named ? named->name : "text").id;
            const auto end = [&](ElementId on) {
                if (!on)
                    return ElementId{};
                Element& e = tx.create(K::MessageOccurrence, interaction);
                e.as<OccurrenceData>() = {on, id};
                return e.id;
            };
            const ElementId send = end(from), receive = end(to);
            auto& data = tx.edit(id).as<MessageData>();
            data.sort = sort;
            data.sendEvent = send;
            data.receiveEvent = receive;
            data.signature = signature;
            return id;
        });
    }
    MessageData data(ElementId id) const { return project.get(id).as<MessageData>(); }
    template <class F> void editMessage(ElementId id, F&& f) {
        change([&](Transaction& tx) {
            f(tx.edit(id));
            return true;
        });
    }
    void arguments(ElementId id, std::vector<std::string> list) {
        editMessage(id, [&](Element& e) { e.as<MessageData>().arguments = std::move(list); });
    }

    std::vector<Diagnostic> found(const std::string& rule) const {
        std::vector<Diagnostic> result;
        for (Diagnostic& d : validate(project, rules, {}))
            if (d.ruleId == rule)
                result.push_back(std::move(d));
        return result;
    }
    // Every fix must remove its problem, and do nothing when run again.
    void fixAll(const std::string& rule) {
        const auto problems = found(rule);
        REQUIRE_FALSE(problems.empty());
        for (int round = 0; round < 2; ++round)
            for (const Diagnostic& d : problems) {
                REQUIRE(d.fix);
                const Project before = project;
                change([&](Transaction& tx) {
                    d.fix(tx);
                    return true;
                });
                if (round == 1)
                    CHECK((project == before));
            }
        CHECK(found(rule).empty());
    }
};

} // namespace

TEST_CASE_FIXTURE(Model, "SEQ-01 lifeline without a class") {
    CHECK(found("SEQ-01").empty());
    const ElementId c = line("c", {});
    REQUIRE(found("SEQ-01").size() == 1);
    CHECK(found("SEQ-01")[0].elements.front() == c);
}

TEST_CASE_FIXTURE(Model, "SEQ-02 only accessible operations") {
    message(MessageSort::SynchCall, a, b, open);
    message(MessageSort::SynchCall, b, b, secret); // its own private operation
    CHECK(found("SEQ-02").empty());
    const ElementId bad = message(MessageSort::SynchCall, a, b, secret);
    const ElementId reply = message(MessageSort::Reply, b, a, secret);
    editMessage(reply, [&](Element& e) { e.as<MessageData>().replyTo = bad; });
    message(MessageSort::AsynchCall, {}, b, secret); // a found message
    CHECK(found("SEQ-02").size() == 2);
    fixAll("SEQ-02");
    CHECK_FALSE(data(reply).signature);
}

TEST_CASE_FIXTURE(Model, "SEQ-03 message and signature") {
    const ElementId signal = add(K::Signal, root(), "Alarm");
    const ElementId call = message(MessageSort::SynchCall, a, b, open);
    const ElementId reply = message(MessageSort::Reply, b, a, open);
    editMessage(reply, [&](Element& e) { e.as<MessageData>().replyTo = call; });
    message(MessageSort::AsynchSignal, a, b, signal);
    message(MessageSort::SynchCall, a, b); // only a text
    CHECK(found("SEQ-03").empty());

    SUBCASE("signal as a call") {
        const ElementId bad = message(MessageSort::SynchCall, a, b, signal);
        fixAll("SEQ-03");
        CHECK(data(bad).sort == MessageSort::AsynchSignal);
    }
    SUBCASE("operation as a signal") {
        const ElementId bad = message(MessageSort::AsynchSignal, a, b, open);
        fixAll("SEQ-03");
        CHECK(data(bad).sort == MessageSort::AsynchCall);
    }
    SUBCASE("other name") {
        editMessage(call, [](Element& e) { e.name = "close"; });
        fixAll("SEQ-03");
        CHECK(project.get(call).name == "open");
    }
    SUBCASE("reply with another operation") {
        editMessage(reply, [&](Element& e) { e.as<MessageData>().signature = secret; });
        fixAll("SEQ-03");
        CHECK(data(reply).signature == open);
    }
}

TEST_CASE_FIXTURE(Model, "SEQ-04 arguments") {
    param(open, "count", primitive("Integer"));
    param(open, "label", primitive("String"));
    param(open, "result", primitive("Boolean"), ParameterDirection::Return);
    const ElementId call = message(MessageSort::SynchCall, a, b, open);
    using List = std::vector<std::string>;
    for (const List& good : {List{}, List{"1", "\"x\""}, List{"-", "-"}, List{"n + 1", "name"}, List{"label = \"x\"", "count = -2"},
                             List{"count = 2"}}) {
        arguments(call, good);
        CHECK(found("SEQ-04").empty());
    }
    const auto key = [&](const List& bad) {
        arguments(call, bad);
        const auto problems = found("SEQ-04");
        return problems.size() == 1 ? problems[0].messageKey : std::to_string(problems.size());
    };
    CHECK(key({"1"}) == "rule_sequence.SEQ-04.count");
    CHECK(key({"\"x\"", "\"x\""}) == "rule_sequence.SEQ-04.type");
    CHECK(key({"1.5", "a"}) == "rule_sequence.SEQ-04.type");
    CHECK(key({"size = 1"}) == "rule_sequence.SEQ-04.name");
    CHECK(key({"count = 1", "a"}) == "rule_sequence.SEQ-04.mixed");
}

TEST_CASE_FIXTURE(Model, "SEQ-05 messages stay in their fragment") {
    const ElementId call = message(MessageSort::AsynchCall, a, b);
    CHECK(found("SEQ-05").empty());
    const ElementId fragment = add(K::CombinedFragment, interaction);
    const ElementId operand = add(K::InteractionOperand, fragment);
    change([&](Transaction& tx) {
        tx.move(data(call).receiveEvent, operand);
        return true;
    });
    CHECK(found("SEQ-05").size() == 1);
    fixAll("SEQ-05");
    CHECK(project.get(data(call).receiveEvent).owner == interaction);
}

TEST_CASE_FIXTURE(Model, "SEQ-06 self messages") {
    const ElementId self = message(MessageSort::SynchCall, b, b);
    CHECK(found("SEQ-06").empty());
    change([&](Transaction& tx) {
        tx.move(data(self).sendEvent, interaction); // to the end
        return true;
    });
    CHECK(found("SEQ-06").size() == 1);
    fixAll("SEQ-06");
}

TEST_CASE_FIXTURE(Model, "SEQ-07 nothing after the destruction") {
    message(MessageSort::AsynchCall, a, b);
    const ElementId end = event(b, {}, {}, K::DestructionOccurrence);
    message(MessageSort::AsynchCall, a, a);
    CHECK(found("SEQ-07").empty());
    message(MessageSort::AsynchCall, a, b);
    REQUIRE(found("SEQ-07").size() == 1);
    CHECK(found("SEQ-07")[0].elements.front() == end);
    fixAll("SEQ-07");

    // A destruction in one operand says nothing about the other one.
    const ElementId fragment = add(K::CombinedFragment, interaction);
    const ElementId first = add(K::InteractionOperand, fragment), second = add(K::InteractionOperand, fragment);
    const ElementId c = line("c", client);
    event(c, {}, first, K::DestructionOccurrence);
    event(c, {}, second);
    CHECK(found("SEQ-07").empty());
}

TEST_CASE("SEQ rules survive damaged models") {
    std::mt19937 random(7);
    for (int round = 0; round < 60; ++round) {
        Model m;
        for (int i = 0; i < 6; ++i) {
            const auto sort = static_cast<MessageSort>(random() % 6);
            m.message(sort, m.a, random() % 2 ? m.a : m.b, m.open);
        }
        m.event(m.b, {}, {}, K::DestructionOccurrence);
        std::vector<ElementId> ids{ElementId{}, ElementId{99999}};
        for (const auto& [id, element] : m.project.elements())
            ids.push_back(id);
        const auto any = [&] { return ids[random() % ids.size()]; };
        m.change([&](Transaction& tx) {
            for (int i = 0; i < 20; ++i) {
                const ElementId id = any();
                if (!tx.project().find(id))
                    continue;
                Element& e = tx.edit(id);
                if (auto* message = std::get_if<MessageData>(&e.data))
                    (random() % 4 == 0   ? message->signature
                     : random() % 3 == 0 ? message->replyTo
                     : random() % 2 == 0 ? message->sendEvent
                                         : message->receiveEvent) = any();
                else if (auto* o = std::get_if<OccurrenceData>(&e.data))
                    (random() % 2 == 0 ? o->covered : o->message) = any();
                else if (auto* l = std::get_if<LifelineData>(&e.data))
                    l->represents = any();
            }
            tx.create(K::Generalization, tx.project().root()).as<RelationshipData>() = {m.client, m.server};
            tx.create(K::Generalization, tx.project().root()).as<RelationshipData>() = {m.server, m.client};
            return true;
        });
        for (const Diagnostic& d : validate(m.project, m.rules, {}))
            if (d.fix)
                m.change([&](Transaction& tx) {
                    d.fix(tx);
                    return true;
                });
        validate(m.project, m.rules, {});
    }
}
