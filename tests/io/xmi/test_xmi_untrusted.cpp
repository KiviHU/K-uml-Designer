#include "xmi_testing.h"

#include "core/sample.h"

#include <random>
#include <set>
#include <stdexcept>

using namespace kuml;
using namespace kuml::testing;
using K = ElementKind;

namespace {

std::string model(const std::string& content) {
    return "<xmi:XMI xmlns:xmi=\"http://www.omg.org/spec/XMI/20110701\" "
           "xmlns:uml=\"http://www.omg.org/spec/UML/20110701\"><uml:Model xmi:id=\"m\" name=\"M\">" +
           content + "</uml:Model></xmi:XMI>";
}

std::string cls(const std::string& id, const std::string& content = "") {
    return "<packagedElement xmi:type=\"uml:Class\" xmi:id=\"" + id + "\" name=\"" + id + "\">" + content +
           "</packagedElement>";
}

// Whatever comes in: a clean error, or a consistent project that can itself be
// exported and imported without any change.
bool checkSurvives(const std::string& text) {
    XmiImportResult first;
    try {
        first = importXmi(text);
    } catch (const std::runtime_error& error) {
        CHECK_MESSAGE(std::string(error.what()).find("inconsistent") == std::string::npos, error.what());
        return false;
    }
    const XmiExportResult again = exportXmi(first.project, {});
    const XmiImportResult second = importXmi(again.text);
    CAPTURE(describe(again.warnings));
    CAPTURE(describe(second.warnings));
    checkSameStructure(first.project, second.project);
    return true;
}

} // namespace

TEST_CASE("files that are not UML models throw") {
    CHECK_THROWS_AS(importXmi(""), std::runtime_error);
    CHECK_THROWS_AS(importXmi("not xml"), std::runtime_error);
    CHECK_THROWS_AS(importXmi("<a><b></a>"), std::runtime_error);
    CHECK_THROWS_AS(importXmi("<html/>"), std::runtime_error);
    CHECK_THROWS_AS(importXmi("<!-- only a comment -->"), std::runtime_error);
    CHECK_THROWS_AS(importXmi("<XMI xmi.version=\"1.2\"><XMI.content/></XMI>"), std::runtime_error);
    CHECK_THROWS_AS(importXmi(std::string("\0\0\0\0", 4)), std::runtime_error);
    const std::string sample = readFixture("class.xmi");
    CHECK_THROWS_AS(importXmi(sample.substr(0, sample.size() / 2)), std::runtime_error);
}

TEST_CASE("missing, skipped and unsuitable targets are reported") {
    const XmiImportResult result = importXmi(model(
        cls("a", "<generalization xmi:id=\"g\" general=\"nowhere\"/>"
                 "<ownedAttribute xmi:id=\"p\" name=\"p\" type=\"actor\"/>"
                 "<ownedAttribute xmi:id=\"q\" name=\"q\" type=\"p\"/>"
                 "<ownedAttribute xmi:id=\"r\" name=\"r\"><type href=\"file:///etc/passwd#x\"/></ownedAttribute>") +
        "<packagedElement xmi:type=\"uml:Collaboration\" xmi:id=\"actor\" name=\"Actor\"/>"));
    CHECK(count(result.warnings, "import.reference_missing") == 1);
    CHECK(count(result.warnings, "import.open_relationship") == 1);
    CHECK(count(result.warnings, "import.reference_skipped") == 1);
    CHECK(count(result.warnings, "import.reference_wrong_kind") == 1);
    CHECK(count(result.warnings, "import.reference_external") == 1);
    CHECK(count(result.warnings, "import.unsupported") == 1);
    CHECK(result.warnings.size() == 6);
    CHECK(findNamed(result.project, K::Property, "r"));
}

TEST_CASE("the first of several equal ids counts") {
    const XmiImportResult result = importXmi(
        model(cls("a") + "<packagedElement xmi:type=\"uml:Class\" xmi:id=\"a\" name=\"second\"/>" +
              cls("b", "<generalization general=\"a\"/>")));
    CHECK(count(result.warnings, "import.duplicate_id") == 1);
    CHECK(result.warnings.size() == 1);
    CHECK(named(result.project, K::Class, "second").externalId.empty());
    CHECK(named(result.project, K::Generalization, "").as<RelationshipData>().target ==
          named(result.project, K::Class, "a").id);
}

TEST_CASE("cycles between elements do not matter to the reader") {
    const XmiImportResult result = importXmi(
        model(cls("a", "<generalization xmi:id=\"g1\" general=\"b\"/>") +
              cls("b", "<generalization xmi:id=\"g2\" general=\"a\"/>")));
    CHECK(result.warnings.empty());
    CHECK(checkSurvives(exportXmi(result.project, {}).text));
}

TEST_CASE("an annotation cannot create an ownership cycle") {
    const auto owned = [](const std::string& owner, const std::string& index) {
        return "<generalization xmi:id=\"g\" general=\"a\"><eAnnotations source=\"KUmlDesigner\"><details key=\"owner\" "
               "value=\"" + owner + "\"/><details key=\"index\" value=\"" + index +
               "\"/></eAnnotations><ownedComment xmi:id=\"c\"/></generalization>";
    };
    for (const char* owner : {"g", "c", "missing", ""}) {
        const XmiImportResult result = importXmi(model(cls("a", owned(owner, "0"))));
        CHECK(count(result.warnings, "import.reference_missing") == 1);
        CHECK(result.project.get(named(result.project, K::Generalization, "").owner).name == "a");
    }
    for (const char* index : {"99999999999999999999999999", "18446744073709551615", "-1", "x", ""}) {
        const XmiImportResult result = importXmi(model(cls("a", owned("m", index)) + cls("b")));
        CHECK(result.project.get(result.project.root()).children.back() ==
              named(result.project, K::Generalization, "").id);
    }
    // Only relationships may be moved.
    const XmiImportResult moved = importXmi(model(
        cls("a", "<eAnnotations source=\"KUmlDesigner\"><details key=\"owner\" value=\"a\"/></eAnnotations>")));
    CHECK(named(moved.project, K::Class, "a").owner == moved.project.root());
}

TEST_CASE("invalid numbers are reported and left out") {
    const auto attribute = [](const std::string& upper) {
        return importXmi(model(cls("a", "<ownedAttribute xmi:id=\"p\" name=\"p\"><upperValue "
                                        "xmi:type=\"uml:LiteralUnlimitedNatural\" value=\"" + upper +
                                            "\"/></ownedAttribute>")));
    };
    for (const char* bad : {"4294967296", "99999999999999999999999999999999", "-2", "1.5", "n", " 1", "0x10", ""}) {
        CAPTURE(bad);
        const XmiImportResult result = attribute(bad);
        CHECK(count(result.warnings, "import.invalid_value") == 1);
        CHECK_FALSE(named(result.project, K::Property, "p").as<PropertyData>().multiplicity);
    }
    CHECK(named(attribute("4294967295").project, K::Property, "p").as<PropertyData>().multiplicity ==
          Multiplicity{1, 4294967295u});
    CHECK(named(attribute("-1").project, K::Property, "p").as<PropertyData>().multiplicity ==
          Multiplicity{1, std::nullopt});
}

TEST_CASE("very deep nesting is cut off") {
    const int depth = 100000;
    std::string packages, unknown;
    for (int i = 0; i < depth; ++i) {
        packages += "<packagedElement xmi:type=\"uml:Package\">";
        unknown += "<x>";
    }
    for (int i = 0; i < depth; ++i) {
        packages += "</packagedElement>";
        unknown += "</x>";
    }
    const XmiImportResult result = importXmi(model(packages));
    CHECK(count(result.warnings, "import.too_deep") == 1);
    CHECK(result.warnings.size() == 1);
    CHECK(result.project.elements().size() < 300);
    CHECK(count(importXmi(model(unknown)).warnings, "import.unsupported") == 1);
}

TEST_CASE("entities and document types are never followed") {
    const std::string bomb = "<!DOCTYPE x [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;&a;\">"
                             "<!ENTITY f SYSTEM \"file:///etc/hostname\">]>";
    const XmiImportResult result = importXmi(bomb + model(cls("a") + "<ownedComment xmi:id=\"c\"><body>&b;&f;</body></ownedComment>"));
    CHECK(count(result.warnings, "import.doctype_ignored") == 1);
    CHECK(named(result.project, K::Comment, "").as<CommentData>().body == "&b;&f;");
}

TEST_CASE("invalid text is repaired") {
    const XmiImportResult result = importXmi(model(cls("a\xFF") + cls("b&#1;")));
    CHECK(count(result.warnings, "import.text_repaired") >= 2);
    CHECK(findNamed(result.project, K::Class, "a\xEF\xBF\xBD"));
    CHECK(findNamed(result.project, K::Class, "b\xEF\xBF\xBD"));
}

TEST_CASE("nothing unknown disappears silently") {
    const XmiImportResult result = importXmi(model(
        cls("a", "<eAnnotations source=\"http://example.org\"/><ownedAttribute xmi:id=\"p\" name=\"p\" isID=\"true\" "
                 "isDerivedUnion=\"false\" visibility=\"secret\"><defaultValue xmi:type=\"uml:InstanceValue\" "
                 "instance=\"i\"/></ownedAttribute><ownedRule xmi:type=\"uml:Constraint\" xmi:id=\"r\" name=\"rule\"/>") +
        "<packagedElement xmi:type=\"uml:Component\" xmi:id=\"k\" name=\"K\"/>"
        "<packagedElement xmi:type=\"uml:Dependency\" xmi:id=\"d\" client=\"a k\" supplier=\"a\"/>"
        "<packagedElement xmi:type=\"uml:Operation\" xmi:id=\"o\" name=\"o\"/>"));
    CHECK(count(result.warnings, "import.annotation_lost") == 1);
    CHECK(arguments(result.warnings, "import.property_lost", "property") == std::vector<std::string>{"isID"});
    CHECK(count(result.warnings, "import.invalid_value") == 1);
    CHECK(arguments(result.warnings, "import.unsupported", "kind") ==
          std::vector<std::string>{"Constraint", "InstanceValue"});
    CHECK(count(result.warnings, "import.converted") == 1);
    CHECK(count(result.warnings, "import.only_first") == 1);
    CHECK(count(result.warnings, "import.wrong_owner") == 1);
    CHECK(named(result.project, K::Class, "K").stereotype == "component");
}

TEST_CASE("other prefixes, reference styles and several models are understood") {
    const XmiImportResult result = importXmi(
        "<x:XMI xmlns:x=\"http://schema.omg.org/spec/XMI/2.1\" xmlns:u=\"http://schema.omg.org/spec/UML/2.1\">"
        "<u:Package x:id=\"one\" name=\"One\"><packagedElement x:type=\"u:Class\" x:id=\"a\" name=\"A\">"
        "<ownedAttribute x:id=\"p\" name=\"p\"><type x:idref=\"b\"/></ownedAttribute>"
        "<ownedAttribute x:id=\"q\" name=\"q\"><type href=\"#b\"/></ownedAttribute></packagedElement></u:Package>"
        "<u:Package x:id=\"two\" name=\"Two\"><packagedElement x:type=\"u:Class\" x:id=\"b\" name=\"B\"/></u:Package>"
        "</x:XMI>");
    CHECK_MESSAGE(result.warnings.empty(), describe(result.warnings));
    const ElementId b = named(result.project, K::Class, "B").id;
    CHECK(named(result.project, K::Property, "p").as<PropertyData>().type == b);
    CHECK(named(result.project, K::Property, "q").as<PropertyData>().type == b);
    CHECK(named(result.project, K::Package, "Two").owner == result.project.root());
}

TEST_CASE("a newer UML version is read with a warning") {
    std::string text = model(cls("a"));
    text.replace(text.find("UML/20110701"), 12, "UML/20991231");
    const XmiImportResult result = importXmi(text);
    CHECK(count(result.warnings, "import.unknown_version") == 1);
    CHECK(findNamed(result.project, K::Class, "a"));
}

TEST_CASE("randomly damaged files with a layout never crash") {
    std::mt19937 random(815);
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    const std::string original = exportXmi(makeSampleProject(), {}).text;
    for (int round = 0; round < 300; ++round) {
        CAPTURE(round);
        std::string text = original;
        for (std::size_t n = 1 + below(4); n > 0; --n) {
            const std::size_t at = below(text.size());
            switch (below(3)) {
            case 0: text[at] = "0123456789+-* :,{}[]a\""[below(22)]; break;
            case 1: text.erase(at, below(60)); break;
            default: text.insert(at, text.substr(below(text.size()), below(120))); break;
            }
        }
        checkSurvives(text);
    }
}

TEST_CASE("randomly damaged files never crash") {
    std::mt19937 random(4711);
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    int readable = 0;
    for (const char* name : {"class.xmi", "class-eclipse.xmi", "usecase.xmi", "state.xmi", "activity.xmi", "sequence.xmi"}) {
        const std::string original = readFixture(name);
        // The words of the file; swapping them keeps the XML well-formed most of the time.
        std::vector<std::pair<std::size_t, std::size_t>> words;
        for (std::size_t start = 0; (start = original.find("=\"", start)) != std::string::npos;) {
            const std::size_t end = original.find('"', start + 2);
            words.emplace_back(start + 2, end - start - 2);
            start = end;
        }
        for (int round = 0; round < 250; ++round) {
            CAPTURE(name);
            CAPTURE(round);
            std::string text = original;
            if (round % 2) {
                std::set<std::size_t> targets; // replaced from the back, so that positions stay valid
                for (std::size_t n = 1 + below(6); n > 0; --n)
                    targets.insert(6 + below(words.size() - 6)); // after the XML header
                for (auto it = targets.rbegin(); it != targets.rend(); ++it) {
                    const auto [from, size] = words[below(words.size())];
                    text.replace(words[*it].first, words[*it].second, original.substr(from, size));
                }
            } else {
                for (std::size_t n = 1 + below(4); n > 0 && !text.empty(); --n) {
                    const std::size_t at = below(text.size());
                    switch (below(4)) {
                    case 0: text[at] = static_cast<char>(below(256)); break;
                    case 1: text.erase(at, below(200)); break;
                    case 2: text.insert(at, text.substr(below(text.size()), below(300))); break;
                    default: text.resize(at); break;
                    }
                }
            }
            readable += checkSurvives(text) ? 1 : 0;
        }
    }
    CHECK(readable > 700); // the test is worth little if most files fail to parse
}

TEST_CASE("damaged behavior elements are reported and survive") {
    const XmiImportResult result = importXmi(model(
        "<packagedElement xmi:type=\"uml:StateMachine\" xmi:id=\"sm\"><region xmi:id=\"r\">"
        "<subvertex xmi:type=\"uml:State\" xmi:id=\"s\"><region xmi:id=\"r2\"/></subvertex>"
        "<transition xmi:id=\"t\" source=\"r\" target=\"nowhere\" guard=\"gone\" kind=\"sideways\">"
        "<trigger xmi:id=\"a\" event=\"s\"/><trigger xmi:id=\"b\"/></transition></region></packagedElement>"
        "<packagedElement xmi:type=\"uml:Interaction\" xmi:id=\"ia\">"
        "<fragment xmi:type=\"uml:CombinedFragment\" xmi:id=\"cf\" covered=\"sm cf\"/>"
        "<fragment xmi:type=\"uml:StateInvariant\" xmi:id=\"si\"/>"
        "<message xmi:id=\"me\" sendEvent=\"me\" signature=\"cf\" messageSort=\"telepathy\"/></packagedElement>"
        "<packagedElement xmi:type=\"uml:CallEvent\" xmi:id=\"unused\"/>"));
    CHECK(count(result.warnings, "import.reference_wrong_kind") == 5);
    CHECK(count(result.warnings, "import.reference_missing") == 1);
    CHECK(count(result.warnings, "import.invalid_value") == 4);
    CHECK(count(result.warnings, "import.unsupported") == 4);
    CHECK(checkSurvives(exportXmi(result.project, {}).text));
}

TEST_CASE("damaged annotations of ours do no harm") {
    const auto annotated = [](const std::string& key, const std::string& value) {
        return model("<eAnnotations source=\"KUmlDesigner\"><details key=\"" + key + "\" value=\"" + value +
                     "\"/></eAnnotations>" + cls("a") + cls("b"));
    };
    for (const char* ids : {"", "x", "0+a", "1+a 1+b", "5+a 5+a", "5*String 5+m", "99999999999999999999+a",
                            "18446744073709551615+a", "281474976710656+a", "7", "7+ 8*nothing 9-gone"}) {
        CAPTURE(ids);
        CHECK(checkSurvives(annotated("ids", ids)));
    }
    for (const char* layout : {"", "{", "[]", "null", "{&quot;format&quot;:&quot;kuml&quot;}"}) {
        CAPTURE(layout);
        const XmiImportResult result = importXmi(annotated("layout", layout));
        CHECK_FALSE(result.hasLayout);
        CHECK(count(result.warnings, "import.layout_invalid") == 1);
    }
    CHECK(checkSurvives(annotated("order", "3 2 1 x 99999999999999999999999999")));
}
