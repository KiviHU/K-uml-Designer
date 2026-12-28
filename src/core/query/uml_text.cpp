#include "core/query/uml_text.h"

#include "core/command/model_edits.h"
#include "core/query/query.h"

#include <algorithm>
#include <limits>
#include <set>
#include <utility>

namespace kuml {

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && isSpace(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back()))
        text.remove_suffix(1);
    return text;
}

// Thrown inside the parser only.
struct Failure {
    UmlTextProblem problem;
};

struct Modifiers {
    bool readOnly = false;
    bool ordered = false;
    bool unique = true;
    bool query = false;
};

// Which words a modifier list may contain, besides those without any effect.
enum class Owner : std::uint8_t { Property, Parameter, Operation };

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    ParsedProperty property() {
        ParsedProperty p;
        p.visibility = visibility();
        p.isDerived = accept('/');
        p.name = name(":=[{(),]}");
        const bool typed = peek() == ':';
        Tail t = tail(Owner::Property);
        if (p.name.empty() && !typed) // 9.5.4 allows an empty name, but not nothing at all
            fail(UmlTextError::NameExpected, nameAt_);
        end();
        p.type = std::move(t.type);
        p.multiplicity = t.multiplicity;
        p.defaultValue = std::move(t.defaultValue);
        p.isReadOnly = t.modifiers.readOnly;
        p.isOrdered = t.modifiers.ordered;
        p.isUnique = t.modifiers.unique;
        return p;
    }

    ParsedParameter parameter() {
        ParsedParameter p;
        p.direction = direction();
        p.name = name(":=[{(),]}");
        const bool typed = peek() == ':';
        if (p.name.empty() && !typed)
            fail(UmlTextError::NameExpected, nameAt_);
        Tail t = tail(Owner::Parameter);
        p.type = std::move(t.type);
        p.multiplicity = t.multiplicity;
        p.defaultValue = std::move(t.defaultValue);
        return p;
    }

    ParsedOperation operation() {
        ParsedOperation op;
        op.visibility = visibility();
        op.name = name("(:{");
        if (op.name.empty())
            fail(UmlTextError::NameExpected, nameAt_);
        if (accept('(') && !accept(')')) {
            do
                op.parameters.push_back(parameter());
            while (accept(','));
            close(')');
        }
        if (accept(':')) {
            op.returnType = type();
            const std::size_t at = position_;
            op.returnMultiplicity = multiplicity();
            if (op.returnType.empty() && !op.returnMultiplicity)
                fail(UmlTextError::TypeExpected, at);
        }
        if (peek() == '{')
            op.isQuery = modifiers(Owner::Operation).query;
        end();
        return op;
    }

    Multiplicity range() {
        const std::size_t at = skipSpace();
        Multiplicity m;
        const std::optional<std::uint32_t> first = bound();
        if (!text_.substr(skipSpace()).starts_with("..")) {
            m.lower = first.value_or(0);
            m.upper = first;
            return m;
        }
        if (!first)
            fail(UmlTextError::LowerBoundUnlimited, at);
        position_ += 2;
        m.lower = *first;
        m.upper = bound();
        if (m.upper && *m.upper < m.lower)
            fail(UmlTextError::BoundsReversed, at);
        return m;
    }

    void end() {
        if (skipSpace() < text_.size())
            unexpected();
    }

private:
    struct Tail {
        std::string type;
        std::optional<Multiplicity> multiplicity;
        std::string defaultValue;
        Modifiers modifiers;
    };

    [[noreturn]] static void fail(UmlTextError error, std::size_t at, std::string detail = {}) {
        throw Failure{{error, at, std::move(detail)}};
    }

    // Names the whole character, not a part of its bytes.
    [[noreturn]] void unexpected() const {
        std::size_t last = position_ + 1;
        while (last < text_.size() && (static_cast<unsigned char>(text_[last]) & 0xC0U) == 0x80U)
            ++last;
        fail(UmlTextError::UnexpectedText, position_, std::string(text_.substr(position_, last - position_)));
    }

    std::size_t skipSpace() {
        while (position_ < text_.size() && isSpace(text_[position_]))
            ++position_;
        return position_;
    }
    char peek() { return skipSpace() < text_.size() ? text_[position_] : '\0'; }
    bool accept(char c) {
        if (skipSpace() >= text_.size() || text_[position_] != c)
            return false;
        ++position_;
        return true;
    }
    void close(char c) {
        if (accept(c))
            return;
        if (position_ < text_.size())
            unexpected();
        fail(UmlTextError::ClosingExpected, position_, std::string(1, c));
    }

    std::optional<Visibility> visibility() {
        if (accept('+'))
            return Visibility::Public;
        if (accept('-'))
            return Visibility::Private;
        if (accept('#'))
            return Visibility::Protected;
        if (accept('~'))
            return Visibility::Package;
        return std::nullopt;
    }

    // "out x" has a direction, while "out : Integer" is a parameter named out.
    ParameterDirection direction() {
        const std::string_view rest = text_.substr(skipSpace());
        for (const auto& [word, value] : {std::pair<std::string_view, ParameterDirection>{"inout", ParameterDirection::InOut},
                                          {"in", ParameterDirection::In},
                                          {"out", ParameterDirection::Out}}) {
            if (!rest.starts_with(word))
                continue;
            const std::string_view after = trimmed(rest.substr(word.size()));
            const bool separate = rest.size() > word.size() && isSpace(rest[word.size()]);
            if (!separate || after.empty() || std::string_view("=[{,)").find(after.front()) != std::string_view::npos)
                continue;
            // With only a type behind it, the word is the name.
            if (after.front() == ':')
                continue;
            position_ += word.size();
            return value;
        }
        return ParameterDirection::In;
    }

    std::string name(std::string_view stops) {
        nameAt_ = skipSpace();
        const std::size_t stop = std::min(text_.find_first_of(stops, position_), text_.size());
        const std::string_view found = trimmed(text_.substr(position_, stop - position_));
        position_ = stop;
        return std::string(found);
    }

    Tail tail(Owner owner) {
        Tail t;
        if (accept(':')) {
            t.type = type();
            const std::size_t at = position_;
            t.multiplicity = multiplicity();
            if (t.type.empty() && !t.multiplicity)
                fail(UmlTextError::TypeExpected, at);
        } else {
            t.multiplicity = multiplicity(); // 9.5.4: possible without a type
        }
        if (accept('='))
            defaultValue(owner, t);
        else if (peek() == '{')
            t.modifiers = modifiers(owner);
        return t;
    }

    // Up to the next part of the notation. Commas are part of the name only in
    // brackets, as in Map<String, Integer>.
    std::string type() {
        const std::size_t begin = skipSpace();
        std::string open;
        for (; position_ < text_.size(); ++position_) {
            const char c = text_[position_];
            if (c == '<' || c == '(') {
                open += c == '<' ? '>' : ')';
            } else if (!open.empty()) {
                if (c == open.back())
                    open.pop_back();
            } else if (c == ':') {
                if (!text_.substr(position_).starts_with("::"))
                    unexpected();
                ++position_;
            } else if (std::string_view("[]={},)>").find(c) != std::string_view::npos) {
                break;
            }
        }
        if (!open.empty())
            fail(UmlTextError::ClosingExpected, position_, std::string(1, open.back()));
        return std::string(trimmed(text_.substr(begin, position_ - begin)));
    }

    std::optional<Multiplicity> multiplicity() {
        if (!accept('['))
            return std::nullopt;
        const Multiplicity m = range();
        close(']');
        return m;
    }

    // A number, or empty for '*'.
    std::optional<std::uint32_t> bound() {
        if (accept('*'))
            return std::nullopt;
        const std::size_t at = skipSpace();
        if (at >= text_.size() || !isDigit(text_[at]))
            fail(UmlTextError::MultiplicityExpected, at);
        std::uint64_t value = 0;
        for (; position_ < text_.size() && isDigit(text_[position_]); ++position_) {
            value = value * 10 + static_cast<std::uint64_t>(text_[position_] - '0');
            if (value > std::numeric_limits<std::uint32_t>::max())
                fail(UmlTextError::NumberTooLarge, at);
        }
        return static_cast<std::uint32_t>(value);
    }

    // The default value is any expression. Braces at its end are modifiers only
    // if they contain nothing else: "= {1, 2}" is a value.
    void defaultValue(Owner owner, Tail& t) {
        const std::size_t begin = skipSpace();
        const std::size_t stop = owner == Owner::Parameter ? expressionEnd(begin) : text_.size();
        std::string_view value = trimmed(text_.substr(begin, stop - begin));
        if (value.empty())
            fail(UmlTextError::DefaultExpected, begin);
        position_ = stop;
        const std::size_t brace = value.back() == '}' ? value.rfind('{') : std::string_view::npos;
        if (brace != std::string_view::npos && !trimmed(value.substr(0, brace)).empty()) {
            Parser braces(text_.substr(0, begin + value.size()));
            braces.position_ = begin + brace;
            try {
                t.modifiers = braces.modifiers(owner);
                value = trimmed(value.substr(0, brace));
            } catch (const Failure& failure) {
                if (failure.problem.error == UmlTextError::UnsupportedModifier)
                    throw;
            }
        }
        t.defaultValue = std::string(value);
    }

public:
    // The next ',' or ')' outside brackets and quotes. A quote without a partner
    // is an ordinary character, as in don't.
    std::size_t expressionEnd(std::size_t from) const {
        std::string open;
        for (std::size_t i = from; i < text_.size(); ++i) {
            const char c = text_[i];
            if (c == '"' || c == '\'') {
                std::size_t partner = i + 1;
                while (partner < text_.size() && text_[partner] != c)
                    partner += text_[partner] == '\\' ? 2U : 1U;
                if (partner < text_.size())
                    i = partner;
            } else if (c == '(' || c == '[' || c == '{') {
                open += c == '(' ? ')' : c == '[' ? ']' : '}';
            } else if (!open.empty() && c == open.back()) {
                open.pop_back();
            } else if (open.empty() && (c == ',' || c == ')')) {
                return i;
            }
        }
        return text_.size();
    }

private:
    Modifiers modifiers(Owner owner) {
        Modifiers m;
        accept('{');
        do {
            const std::size_t at = skipSpace();
            const std::string word = name(",}");
            if (!apply(m, owner, word))
                fail(known(word) ? UmlTextError::UnsupportedModifier : UmlTextError::UnknownModifier, at, word);
        } while (accept(','));
        close('}');
        return m;
    }

    static bool apply(Modifiers& m, Owner owner, std::string_view word) {
        if (word == "unordered" || word == "unique") // the default
            return true;
        if (owner == Owner::Operation && word == "query")
            return m.query = true;
        if (owner != Owner::Property) // the model has no place for the others
            return false;
        if (word == "readOnly")
            return m.readOnly = true;
        if (word == "ordered" || word == "seq" || word == "sequence")
            m.ordered = true;
        if (word == "nonunique" || word == "seq" || word == "sequence")
            m.unique = false;
        return word == "ordered" || word == "nonunique" || word == "seq" || word == "sequence";
    }

    static bool known(std::string_view word) {
        for (const std::string_view other : {"readOnly", "union", "ordered", "nonunique", "seq", "sequence", "id", "query"})
            if (word == other)
                return true;
        return word.starts_with("subsets ") || word.starts_with("redefines ");
    }

    std::string_view text_;
    std::size_t position_ = 0;
    std::size_t nameAt_ = 0; // where the last name should have been
};

template <class T, class Read>
UmlTextResult<T> parse(std::string_view text, Read&& read) {
    Parser parser(text);
    try {
        T value = read(parser);
        parser.end();
        return {std::move(value), {}};
    } catch (const Failure& failure) {
        return {std::nullopt, failure.problem};
    }
}

} // namespace

UmlTextResult<Multiplicity> parseMultiplicity(std::string_view text) {
    return parse<Multiplicity>(text, [](Parser& p) { return p.range(); });
}
UmlTextResult<ParsedProperty> parseProperty(std::string_view text) {
    return parse<ParsedProperty>(text, [](Parser& p) { return p.property(); });
}
UmlTextResult<ParsedParameter> parseParameter(std::string_view text) {
    return parse<ParsedParameter>(text, [](Parser& p) { return p.parameter(); });
}
UmlTextResult<ParsedOperation> parseOperation(std::string_view text) {
    return parse<ParsedOperation>(text, [](Parser& p) { return p.operation(); });
}

std::vector<std::string> splitArguments(std::string_view text) {
    std::vector<std::string> arguments;
    if (trimmed(text).empty())
        return arguments;
    const Parser parser(text);
    for (std::size_t begin = 0; begin <= text.size();) {
        std::size_t stop = parser.expressionEnd(begin);
        while (stop < text.size() && text[stop] == ')') // has no opening bracket: ordinary text
            stop = parser.expressionEnd(stop + 1);
        arguments.emplace_back(trimmed(text.substr(begin, stop - begin)));
        begin = stop + 1;
    }
    return arguments;
}

// --- Types -------------------------------------------------------------------

bool isTypeKind(ElementKind kind) { return std::holds_alternative<ClassifierData>(defaultData(kind)); }

std::vector<ElementId> typesNamed(const Project& project, std::string_view name) {
    const std::size_t colons = name.rfind("::");
    const std::string_view simple = colons == std::string_view::npos ? name : name.substr(colons + 2);
    std::vector<ElementId> found;
    if (simple.empty())
        return found;
    for (const auto& [id, element] : project.elements()) {
        if (element.name != simple || !isTypeKind(element.kind))
            continue;
        const std::string full = simple.size() == name.size() ? std::string() : qualifiedName(project, id);
        if (full.empty() || full == name || full.ends_with("::" + std::string(name)))
            found.push_back(id);
    }
    return found;
}

ElementId returnParameter(const Project& project, ElementId operation) {
    if (const Element* element = project.find(operation))
        for (const ElementId id : element->children) {
            const Element* child = project.find(id);
            const auto* p = child ? child->tryAs<ParameterData>() : nullptr;
            if (p && p->direction == ParameterDirection::Return)
                return id;
        }
    return {};
}

namespace {

// The type an element has now, whatever its kind.
ElementId currentType(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    if (!element)
        return {};
    if (const auto* p = element->tryAs<PropertyData>())
        return p->type;
    const auto* p = element->tryAs<ParameterData>();
    return p ? p->type : ElementId{};
}

bool keepsType(const Project& project, ElementId type, const std::string& name) {
    const Element* element = project.find(type);
    return element && (element->name == name || (!name.empty() && qualifiedName(project, type) == name));
}

ElementId resolved(const Project& project, ElementId element, const std::string& name, const TypeAnswers& answers) {
    const ElementId now = currentType(project, element);
    if (keepsType(project, now, name))
        return now;
    if (const auto answer = answers.find(name); answer != answers.end())
        return answer->second;
    const std::vector<ElementId> found = typesNamed(project, name);
    return found.size() == 1 ? found.front() : ElementId{};
}

class OpenTypes {
public:
    explicit OpenTypes(const Project& project) : project_(project) {}
    void check(ElementId element, const std::string& name) {
        if (name.empty() || keepsType(project_, currentType(project_, element), name) || !seen_.insert(name).second)
            return;
        std::vector<ElementId> candidates = typesNamed(project_, name);
        if (candidates.size() != 1)
            found.push_back({name, std::move(candidates)});
    }
    std::vector<OpenType> found;

private:
    const Project& project_;
    std::set<std::string> seen_;
};

// For each parsed parameter the existing one that it describes, or empty.
std::vector<ElementId> matchParameters(const Project& project, ElementId operation, const ParsedOperation& parsed) {
    std::vector<ElementId> matches(parsed.parameters.size());
    const Element* element = project.find(operation);
    if (!element)
        return matches;
    std::vector<ElementId> existing;
    for (const ElementId id : element->children) {
        const Element* child = project.find(id);
        const auto* p = child ? child->tryAs<ParameterData>() : nullptr;
        if (p && p->direction != ParameterDirection::Return)
            existing.push_back(id);
    }
    std::set<ElementId> used;
    for (std::size_t i = 0; i < matches.size(); ++i)
        for (const ElementId id : existing)
            if (!used.contains(id) && project.get(id).name == parsed.parameters[i].name) {
                matches[i] = id;
                used.insert(id);
                break;
            }
    for (std::size_t i = 0; i < matches.size() && i < existing.size(); ++i)
        if (!matches[i] && used.insert(existing[i]).second)
            matches[i] = existing[i];
    return matches;
}

} // namespace

std::vector<OpenType> openTypes(const Project& project, ElementId element, const ParsedProperty& parsed) {
    OpenTypes open(project);
    open.check(element, parsed.type);
    return std::move(open.found);
}

std::vector<OpenType> openTypes(const Project& project, ElementId element, const ParsedParameter& parsed) {
    OpenTypes open(project);
    open.check(element, parsed.type);
    return std::move(open.found);
}

std::vector<OpenType> openTypes(const Project& project, ElementId element, const ParsedOperation& parsed) {
    OpenTypes open(project);
    const std::vector<ElementId> matches = matchParameters(project, element, parsed);
    for (std::size_t i = 0; i < matches.size(); ++i)
        open.check(matches[i], parsed.parameters[i].type);
    open.check(returnParameter(project, element), parsed.returnType);
    return std::move(open.found);
}

void applyUmlText(Transaction& tx, ElementId id, const ParsedProperty& parsed, const TypeAnswers& answers) {
    const ElementId type = resolved(tx.project(), id, parsed.type, answers);
    Element& element = tx.edit(id);
    if (parsed.visibility)
        element.visibility = *parsed.visibility;
    element.name = parsed.name;
    auto& p = element.as<PropertyData>();
    p.type = type;
    p.multiplicity = parsed.multiplicity;
    p.defaultValue = parsed.defaultValue;
    p.isDerived = parsed.isDerived;
    p.isReadOnly = parsed.isReadOnly;
    p.isOrdered = parsed.isOrdered;
    p.isUnique = parsed.isUnique;
}

void applyUmlText(Transaction& tx, ElementId id, const ParsedParameter& parsed, const TypeAnswers& answers) {
    const ElementId type = resolved(tx.project(), id, parsed.type, answers);
    Element& element = tx.edit(id);
    element.name = parsed.name;
    element.as<ParameterData>() = {type, parsed.direction, parsed.multiplicity, parsed.defaultValue};
}

void applyUmlText(Transaction& tx, ElementId id, const ParsedOperation& parsed, const TypeAnswers& answers) {
    const Project& project = tx.project();
    const std::vector<ElementId> matches = matchParameters(project, id, parsed);
    {
        Element& element = tx.edit(id);
        if (parsed.visibility)
            element.visibility = *parsed.visibility;
        element.name = parsed.name;
        element.as<OperationData>().isQuery = parsed.isQuery;
    }

    std::set<ElementId> gone;
    for (const ElementId child : project.get(id).children) {
        const Element* e = project.find(child);
        const auto* p = e ? e->tryAs<ParameterData>() : nullptr;
        if (p && p->direction != ParameterDirection::Return && std::ranges::find(matches, child) == matches.end())
            gone.insert(child);
    }

    ElementId result = returnParameter(project, id);
    const bool wanted = !parsed.returnType.empty() || parsed.returnMultiplicity;
    if (wanted) {
        const ElementId type = resolved(project, result, parsed.returnType, answers);
        if (!result)
            result = tx.create(ElementKind::Parameter, id).id;
        auto& p = tx.edit(result).as<ParameterData>();
        p.direction = ParameterDirection::Return;
        p.type = type;
        p.multiplicity = parsed.returnMultiplicity;
    } else if (result && (project.find(project.get(result).as<ParameterData>().type) ||
                          project.get(result).as<ParameterData>().multiplicity)) {
        gone.insert(result); // one that the text did not show stays
    }

    // In the order of the text, and in front of the result.
    for (std::size_t i = 0; i < matches.size(); ++i) {
        ElementId parameter = matches[i];
        if (!parameter)
            parameter = tx.create(ElementKind::Parameter, id, {}, i).id;
        const std::vector<ElementId>& siblings = project.get(id).children;
        if (i >= siblings.size() || siblings[i] != parameter)
            tx.move(parameter, id, i);
        applyUmlText(tx, parameter, parsed.parameters[i], answers);
    }
    eraseElements(tx, gone);
}

} // namespace kuml
