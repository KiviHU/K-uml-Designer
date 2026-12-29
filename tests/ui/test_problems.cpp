#include "../core/builder.h"
#include "core/command/model_edits.h"
#include "headless.h"
#include "ui/panels/panel.h"
#include "ui/panels/problems.h"

#include <doctest/doctest.h>

#include <memory>
#include <stdexcept>

using namespace kuml;

namespace {

// A rule whose fix is broken in a chosen way.
class BadFixRule : public Rule {
public:
    explicit BadFixRule(bool throws) : throws_(throws) {}
    std::string id() const override { return "BAD-01"; }
    std::string titleKey() const override { return "app.title"; }
    std::string reference() const override { return {}; }
    Severity defaultSeverity() const override { return Severity::Error; }
    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        Diagnostic d;
        d.ruleId = id();
        d.messageKey = "app.title";
        d.elements = {project.root()};
        d.fix = [throws = throws_](Transaction& tx) {
            if (!throws)
                return; // does not help
            tx.create(ElementKind::Class, tx.project().root(), "half done");
            throw std::runtime_error("boom");
        };
        out.push_back(std::move(d));
    }

private:
    bool throws_;
};

// A project with reversed multiplicities (CLS-07) on `count` attributes.
struct Fixture {
    explicit Fixture(int count) {
        context.rules = RuleRegistry::createDefault();
        test::Builder b;
        const ElementId owner = b.cls("Order");
        for (int i = 0; i < count; ++i) {
            const ElementId id = b.add(ElementKind::Property, owner, "a" + std::to_string(i));
            b.change([&](Transaction& tx) {
                tx.edit(id).as<PropertyData>().multiplicity = Multiplicity{3, 1};
                return true;
            });
        }
        context.project = std::move(b.project);
        check();
    }
    void check() { context.diagnostics = validate(context.project, context.rules, context.settings.rules); }
    test::Headless ui;
    AppContext context;
};

} // namespace

TEST_CASE("a quick fix is one undo step, and an outdated one changes nothing") {
    Fixture f(1);
    REQUIRE(f.context.diagnostics.size() == 1);
    const Diagnostic problem = f.context.diagnostics[0];
    const Project before = f.context.project;
    f.context.validateNow = false;

    CHECK(applyFix(f.context, problem));
    CHECK(f.context.validateNow);
    CHECK(validate(f.context.project, f.context.rules, {}).empty());
    const std::size_t revision = f.context.stack.revision();

    CHECK_FALSE(applyFix(f.context, problem)); // gone meanwhile
    CHECK(f.context.stack.revision() == revision);
    f.context.stack.undo(f.context.project);
    CHECK((f.context.project == before));
    CHECK_FALSE(f.context.stack.canUndo());
}

TEST_CASE("fix all fixes every problem of one rule in one undo step") {
    Fixture f(3);
    const Project before = f.context.project;
    CHECK(applyFixes(f.context, "CLS-07") == 3);
    CHECK(validate(f.context.project, f.context.rules, {}).empty());
    f.context.stack.undo(f.context.project);
    CHECK((f.context.project == before));
    CHECK_FALSE(f.context.stack.canUndo());
    CHECK(applyFixes(f.context, "NONE-01") == 0);
}

TEST_CASE("a fix that fails or does not help is harmless") {
    Fixture f(0);
    const Project before = f.context.project;
    f.context.rules = {};
    f.context.rules.add(std::make_unique<BadFixRule>(true));
    f.check();
    CHECK_FALSE(applyFix(f.context, f.context.diagnostics.at(0)));
    CHECK_FALSE(f.context.error.empty());
    CHECK(f.context.errorDetail == "boom");
    CHECK((f.context.project == before));

    f.context.rules = {};
    f.context.rules.add(std::make_unique<BadFixRule>(false));
    CHECK(applyFixes(f.context, "BAD-01") == 0); // tried once, not for ever
    CHECK_FALSE(f.context.stack.canUndo());
}

TEST_CASE("the problems panel draws its buttons and runs the one that is clicked") {
    Fixture f(2);
    const std::unique_ptr<Panel> panel = createProblemsPanel();
    const auto draw = [&] { panel->draw(f.context); };
    f.ui.frame(draw);
    f.ui.frame(draw);
    // The buttons are in the last column.
    bool clicked = false;
    for (float x = test::Headless::kSize.x - 20; !clicked && x > test::Headless::kSize.x - 140; x -= 30)
        clicked = f.ui.clickUntil(x, draw, [&] { return f.context.stack.canUndo(); });
    CHECK(clicked);

    f.context.diagnostics.clear();
    CHECK_NOTHROW(f.ui.frame(draw));
}
