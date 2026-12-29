// Reads untrusted files. Rules that keep it safe: only parsing errors throw,
// everything else is a warning; no recursion over the input; nothing outside
// the text is ever opened, so external references stay unresolved.

#include "io/xmi/xmi_codec.h"
#include "io/xmi/xmi_layout.h"
#include "io/xmi/xmi_support.h"

#include <algorithm>
#include <charconv>
#include <deque>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace kuml {

namespace xmi {

namespace {

// Calls visit(node) for everything below top, in document order.
template <class Visit>
void visitBelow(pugi::xml_node top, Visit visit) {
    pugi::xml_node node = top.first_child();
    while (node) {
        visit(node);
        if (node.first_child()) {
            node = node.first_child();
            continue;
        }
        while (node != top && !node.next_sibling())
            node = node.parent();
        if (node == top)
            return;
        node = node.next_sibling();
    }
}

std::vector<std::string> split(std::string_view text) {
    std::vector<std::string> words;
    while (true) {
        const std::size_t start = text.find_first_not_of(" \t\r\n");
        if (start == std::string_view::npos)
            return words;
        text.remove_prefix(start);
        const std::size_t end = std::min(text.find_first_of(" \t\r\n"), text.size());
        words.emplace_back(text.substr(0, end));
        text.remove_prefix(end);
    }
}

std::string_view localName(std::string_view name) {
    const std::size_t colon = name.rfind(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

class Reader;

class ElementInput final : public Input {
public:
    ElementInput(Reader& reader, ElementId id, pugi::xml_node node, XmiDialect::Annotations annotations)
        : reader_(reader), id_(id), node_(node), annotations_(std::move(annotations)) {}

    pugi::xml_node node() const override { return node_; }
    std::optional<std::string> text(const char* name) override;
    bool flag(const char* name, bool usual) override;
    std::vector<ElementId> references(const char* feature, KindFilter allowed) override;
    ElementId reference(const char* feature, KindFilter allowed) override;
    std::optional<std::string> value(const char* feature) override;
    std::optional<std::string> annotation(const char* key) const override {
        const auto it = annotations_.own.find(key);
        return it == annotations_.own.end() ? std::nullopt : std::optional(it->second);
    }
    void consume(pugi::xml_node part) override;
    void use(std::string_view name) override { used_.emplace_back(name); }
    std::string typeOf(pugi::xml_node part) const override;
    std::optional<std::string> valueOf(pugi::xml_node part) override;
    pugi::xml_node nodeWithId(const std::string& id) const override;
    std::string linkOf(pugi::xml_node part, const char* feature) const override;
    ElementId referenceById(const std::string& id, const char* feature, KindFilter allowed) override;
    std::string clean(std::string_view text) override;
    void report(pugi::xml_node part) override;
    Element& element(ElementId id) override;
    std::optional<std::string> annotationOf(ElementId id, const char* key) const override;
    void warn(XmiMessage finding) override;
    void invalid(const char* property, std::string_view value) override;

    ElementId id() const { return id_; }
    const XmiDialect::Annotations& annotations() const { return annotations_; }
    void reportLeftovers();

private:
    bool isUsed(std::string_view name) const { return std::ranges::find(used_, name) != used_.end(); }
    void addReference(std::vector<ElementId>& result, const char* feature, const std::string& target, bool external,
                      KindFilter allowed);

    Reader& reader_;
    ElementId id_;
    pugi::xml_node node_;
    XmiDialect::Annotations annotations_;
    std::vector<std::string> used_; // attributes and child elements that were understood
};

class Reader {
public:
    explicit Reader(const std::string& text) {
        // The DOCTYPE is kept only to report it. pugixml neither expands
        // entities declared there nor loads anything it refers to.
        const unsigned options = pugi::parse_default | pugi::parse_ws_pcdata_single | pugi::parse_merge_pcdata |
                                 pugi::parse_doctype;
        const pugi::xml_parse_result result = document_.load_buffer(text.data(), text.size(), options);
        if (!result)
            throw std::runtime_error("not a well-formed XML file: " + std::string(result.description()) +
                                     " at offset " + std::to_string(result.offset));
    }

    XmiImportResult run() {
        findNamespaces();
        indexIds();
        build();
        for (ElementInput& input : inputs_)
            read(input);
        for (ElementInput& input : inputs_)
            if (const Codec* codec = codecFor(element(input.id()).kind); codec->complete)
                codec->complete(input, element(input.id()));
        for (ElementInput& input : inputs_)
            input.reportLeftovers();
        restoreOwners();
        for (const pugi::xml_node node : applications_)
            applyStereotype(node);
        for (const pugi::xml_node event : events_)
            if (!used_.contains(event.hash_value()))
                reportSkipped(event, "import.unsupported");

        XmiImportResult result;
        std::map<DiagramId, Diagram> diagrams;
        if (const auto ids = annotationOf(root_, key::ids)) {
            std::map<std::string, ElementId> known(ids_.begin(), ids_.end());
            restoreIds(elements_, root_, *ids, annotationOf(rootBefore_, key::order).value_or(""), known);
        }
        if (const auto layout = annotationOf(rootBefore_, key::layout))
            result.hasLayout = readLayout(*layout, elements_, diagrams, warnings_);
        try {
            result.project = Project::assemble(root_, std::move(elements_), std::move(diagrams));
        } catch (const std::exception& error) { // would be a bug in this file
            throw std::runtime_error(std::string("inconsistent model: ") + error.what());
        }
        result.warnings = std::move(warnings_);
        return result;
    }

    // --- Used by ElementInput -----------------------------------------------------

    void warn(XmiMessage finding) { warnings_.push_back(std::move(finding)); }
    Element& element(ElementId id) { return elements_.at(id); }
    // An event or a constraint: part of an element, though it may stand elsewhere.
    void consume(pugi::xml_node node) {
        handled_.insert(node.hash_value());
        used_.insert(node.hash_value());
    }
    pugi::xml_node nodeWithId(const std::string& id) const {
        const auto it = nodes_.find(id);
        return it == nodes_.end() ? pugi::xml_node() : it->second;
    }
    const std::string& idRefAttribute() const { return idRef_; }

    std::optional<std::string> annotationOf(ElementId id, const char* key) const {
        const auto it = inputOf_.find(id);
        return it == inputOf_.end() ? std::nullopt : it->second->annotation(key);
    }

    std::string label(const Element& element) const {
        if (!element.name.empty())
            return element.name;
        const Element* owner = element.owner ? &elements_.at(element.owner) : nullptr;
        return owner && !owner->name.empty() ? owner->name + "::" + element.externalId : element.externalId;
    }

    std::string clean(std::string_view text, const Element& element) {
        std::string result = cleanText(text);
        if (result != text)
            warn(message("import.text_repaired", {{"name", label(element)}}));
        return result;
    }

    // Empty result: the id does not exist. An empty ElementId: it exists, but
    // the element was not imported.
    std::optional<ElementId> findId(const std::string& id) const {
        const auto it = ids_.find(id);
        return it == ids_.end() ? std::nullopt : std::optional(it->second);
    }

    ElementId predefined(const std::string& name) {
        for (const ElementId id : predefined_)
            if (elements_.at(id).name == name)
                return id;
        return addPredefined(name);
    }

    bool isHandled(pugi::xml_node node) const { return handled_.contains(node.hash_value()); }

    void reportSkipped(pugi::xml_node node, const char* reason) {
        handled_.insert(node.hash_value());
        std::size_t nested = 0;
        visitBelow(node, [&](pugi::xml_node below) { nested += below.attribute(id_.c_str()) ? 1 : 0; });
        const std::string type = typeOf(node);
        const std::string name = node.attribute("name").value();
        warn(message(reason, {{"kind", cleanText(type.empty() ? node.name() : type)},
                              {"name", cleanText(name.empty() ? node.attribute(id_.c_str()).value() : name)},
                              {"count", std::to_string(nested)}}));
    }

private:
    // --- Frame ---------------------------------------------------------------------

    void findNamespaces() {
        const pugi::xml_node root = document_.document_element();
        if (!root)
            throw std::runtime_error("the file contains no XML element");
        if (std::string_view(root.name()) == "XMI" && root.attribute("xmi.version"))
            throw std::runtime_error("XMI 1.x (UML 1.x) files are not supported");
        for (const pugi::xml_node node : document_.children())
            if (node.type() == pugi::node_doctype)
                warn(message("import.doctype_ignored"));

        std::string xmi = "xmi";
        const auto inspect = [&](pugi::xml_node node) {
            for (const pugi::xml_attribute attribute : node.attributes()) {
                const std::string_view name = attribute.name();
                if (!name.starts_with("xmlns:"))
                    continue;
                const auto kind = XmiDialect::classify(attribute.value());
                if (kind == XmiDialect::Namespace::Xmi)
                    xmi = localName(name);
                else if (kind != XmiDialect::Namespace::Other)
                    uml_ = localName(name);
                if (kind == XmiDialect::Namespace::UnknownUml)
                    warn(message("import.unknown_version", {{"namespace", cleanText(attribute.value())}}));
            }
        };
        inspect(root);
        for (const pugi::xml_node node : root.children())
            inspect(node);
        id_ = xmi + ":id";
        idRef_ = xmi + ":idref";
        type_ = xmi + ":type";
    }

    void indexIds() {
        visitBelow(document_, [&](pugi::xml_node node) {
            const pugi::xml_attribute id = node.attribute(id_.c_str());
            if (id)
                nodes_.try_emplace(id.value(), node);
            if (id && !ids_.try_emplace(id.value()).second) {
                duplicates_.insert(node.hash_value());
                warn(message("import.duplicate_id", {{"id", cleanText(id.value())}}));
            }
        });
    }

public:
    // The metaclass without the prefix of UML; other prefixes stay.
    std::string typeOf(pugi::xml_node node) const {
        std::string_view type = node.attribute(type_.c_str()).value();
        if (type.empty())
            type = node.attribute("xsi:type").value();
        if (type.empty()) {
            const std::string_view tag = node.name();
            if (isUml(tag))
                type = tag;
            else if (const char* implied = impliedType(tag))
                return implied;
        }
        if (isUml(type))
            type.remove_prefix(uml_.size() + 1);
        return std::string(type);
    }

private:
    bool isUml(std::string_view name) const {
        return name.size() > uml_.size() && name.starts_with(uml_) && name[uml_.size()] == ':';
    }

    // --- Building the tree -------------------------------------------------------------

    struct Open {
        pugi::xml_node node;
        ElementId owner;
        int depth;
    };

    void build() {
        const pugi::xml_node top = document_.document_element();
        std::vector<pugi::xml_node> models;
        if (isUml(top.name())) {
            models.push_back(top);
        } else {
            for (const pugi::xml_node node : top.children()) {
                if (node.type() != pugi::node_element || localName(node.name()) == "Documentation")
                    continue;
                if (isUml(node.name()))
                    models.push_back(node);
                else if (std::ranges::any_of(node.attributes(), [](pugi::xml_attribute a) {
                             return std::string_view(a.name()).starts_with("base_");
                         }))
                    applications_.push_back(node);
                else
                    reportSkipped(node, "import.unsupported");
            }
        }
        const auto isPackage = [&](pugi::xml_node node) {
            const std::string type = typeOf(node);
            return type == "Model" || type == "Package";
        };
        if (std::ranges::none_of(models, isPackage))
            throw std::runtime_error("the file contains no UML model");

        std::vector<Open> open;
        if (models.size() == 1) {
            root_ = rootBefore_ = add(ElementKind::Package, {}, models.front());
            addPredefinedTypes(annotationOf(root_, key::primitives).value_or(kPredefinedList));
            pushChildren(open, models.front(), root_, 1);
        } else {
            root_ = add(ElementKind::Package, {}, {});
            elements_.at(root_).name = "Model";
            addPredefinedTypes(kPredefinedList);
            for (auto it = models.rbegin(); it != models.rend(); ++it)
                open.push_back({*it, root_, 1});
        }
        while (!open.empty()) {
            const Open next = open.back();
            open.pop_back();
            enter(open, next);
        }
    }

    void pushChildren(std::vector<Open>& open, pugi::xml_node node, ElementId id, int depth) {
        const std::size_t start = open.size();
        for (const pugi::xml_node child : node.children())
            if (child.type() == pugi::node_element)
                open.push_back({child, id, depth});
        std::reverse(open.begin() + static_cast<std::ptrdiff_t>(start), open.end());
    }

    // Creates the element of a node, if it is a contained element at all.
    void enter(std::vector<Open>& open, const Open& next) {
        const pugi::xml_node node = next.node;
        if (node.attribute("href") || node.attribute(idRef_.c_str()) || XmiDialect::isAnnotation(node))
            return;
        std::string type = typeOf(node);
        std::string stereotype;
        std::optional<XmiMessage> converted;
        if (type == "Model") {
            type = "Package";
        } else if (const auto substitute = XmiDialect::substitute(type)) {
            converted = message("import.converted", {{"kind", type},
                                                     {"name", cleanText(node.attribute("name").value())},
                                                     {"target", substitute->umlType}});
            type = substitute->umlType;
            stereotype = substitute->stereotype;
        }
        if (type == "CallEvent" || type == "SignalEvent" || type == "ChangeEvent" || type == "TimeEvent" ||
            type == "AnyReceiveEvent") { // read by the triggers that use them
            if (elements_.at(next.owner).kind == ElementKind::Package) {
                handled_.insert(node.hash_value());
                events_.push_back(node);
                return;
            }
        }
        const Codec* codec = codecFor(type);
        if (!codec) // may be a value that the codec of the owner knows; else reported later
            return;
        Element& owner = elements_.at(next.owner);
        if (!containmentRole(owner.kind, codec->kind)) {
            reportSkipped(node, "import.wrong_owner");
            return;
        }
        if (next.depth > kMaxDepth) {
            reportSkipped(node, "import.too_deep");
            return;
        }
        if (codec->kind == ElementKind::Comment) {
            const auto annotations = XmiDialect::readAnnotations(node).own;
            const auto role = annotations.find(key::role);
            if (role != annotations.end() && role->second == "documentation" && owner.documentation.empty()) {
                const pugi::xml_attribute body = node.attribute("body");
                owner.documentation = clean(body ? body.value() : node.child("body").child_value(), owner);
                handled_.insert(node.hash_value());
                return;
            }
        }
        if (converted)
            warn(*std::move(converted));
        const ElementId id = add(codec->kind, next.owner, node);
        elements_.at(id).stereotype = stereotype;
        pushChildren(open, node, id, next.depth + 1);
    }

    ElementId add(ElementKind kind, ElementId owner, pugi::xml_node node) {
        const ElementId id{elements_.size() + 1};
        Element element;
        element.id = id;
        element.kind = kind;
        element.owner = owner;
        element.data = defaultData(kind);
        if (owner)
            elements_.at(owner).children.push_back(id);
        if (node) {
            handled_.insert(node.hash_value());
            const std::string externalId = node.attribute(id_.c_str()).value();
            if (!externalId.empty() && !duplicates_.contains(node.hash_value())) {
                ids_[externalId] = id;
                element.externalId = cleanText(externalId);
            }
            inputs_.emplace_back(*this, id, node, XmiDialect::readAnnotations(node));
            inputOf_[id] = &inputs_.back();
        }
        elements_.emplace(id, std::move(element));
        return id;
    }

    void addPredefinedTypes(const std::string& names) {
        for (const std::string& name : split(names))
            if (std::ranges::find(kPredefined, name) != std::end(kPredefined))
                predefined(name);
    }

    ElementId addPredefined(const std::string& name) {
        const ElementId id = add(ElementKind::PrimitiveType, root_, {});
        elements_.at(id).name = name;
        std::vector<ElementId>& siblings = elements_.at(root_).children;
        siblings.pop_back();
        siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(predefined_.size()), id);
        predefined_.push_back(id);
        return id;
    }

    // --- Content ----------------------------------------------------------------------

    void read(ElementInput& input) {
        Element& element = elements_.at(input.id());
        const auto common = [&](const char* name) {
            return isNamed(element.kind) ? input.text(name) : input.annotation(name);
        };
        element.name = common(key::name).value_or("");
        if (const std::optional<std::string> visibility = common(key::visibility)) {
            if (const std::optional<Visibility> value = visibilityFrom(*visibility))
                element.visibility = *value;
            else
                input.invalid(key::visibility, *visibility);
        }
        if (const std::optional<std::string> own = input.annotation(key::stereotype))
            element.stereotype = *own;
        else if (!input.annotations().stereotype.empty())
            element.stereotype = clean(input.annotations().stereotype, element);
        codecFor(element.kind)->read(input, element);
    }

    // Puts relationships back to where our model keeps them.
    void restoreOwners() {
        struct Move {
            ElementId id;
            std::size_t index;
        };
        std::map<ElementId, std::vector<Move>> moves;
        std::unordered_set<ElementId> moved;
        for (const ElementInput& input : inputs_) {
            Element& element = elements_.at(input.id());
            const std::optional<std::string> ownerId = input.annotation(key::owner);
            if (!ownerId || !isPlacedByEnd(element.kind))
                continue;
            const ElementId owner = findId(*ownerId).value_or(ElementId{});
            // Such an owner is never inside the relationship, so no cycle can arise.
            if (!owner || !canOwnRelationships(elements_.at(owner).kind)) {
                warn(message("import.reference_missing",
                             {{"name", label(element)}, {"property", key::owner}, {"id", cleanText(*ownerId)}}));
                continue;
            }
            const std::string index = input.annotation(key::index).value_or("");
            std::size_t position = std::numeric_limits<std::size_t>::max(); // unknown: at the end
            std::from_chars(index.data(), index.data() + index.size(), position);
            moves[owner].push_back({element.id, position});
            moved.insert(element.id);
        }
        std::set<ElementId> changed;
        for (const ElementId id : moved)
            changed.insert(elements_.at(id).owner);
        for (const ElementId id : changed)
            std::erase_if(elements_.at(id).children, [&](ElementId child) { return moved.contains(child); });

        for (auto& [owner, list] : moves) {
            std::ranges::stable_sort(list, {}, &Move::index);
            std::vector<ElementId>& old = elements_.at(owner).children;
            const std::size_t offset = owner == root_ ? predefined_.size() : 0; // not counted by the index
            std::vector<ElementId> children;
            auto next = list.begin();
            for (const ElementId child : old) {
                for (; next != list.end() && children.size() >= offset && next->index <= children.size() - offset; ++next)
                    children.push_back(next->id);
                children.push_back(child);
            }
            for (; next != list.end(); ++next)
                children.push_back(next->id);
            old = std::move(children);
            for (const Move& move : list)
                elements_.at(move.id).owner = owner;
        }
    }

    // <Profile:Name xmi:id="..." base_Class="..."/> next to the model.
    void applyStereotype(pugi::xml_node node) {
        const std::string name = cleanText(localName(node.name()));
        bool hasValues = node.first_child() && node.first_child().type() == pugi::node_element;
        for (const pugi::xml_attribute attribute : node.attributes()) {
            const std::string_view attributeName = attribute.name();
            if (!attributeName.starts_with("base_")) {
                hasValues = hasValues || attributeName.find(':') == std::string_view::npos;
                continue;
            }
            const ElementId id = findId(attribute.value()).value_or(ElementId{});
            if (!id) {
                warn(message("import.reference_missing", {{"name", name},
                                                          {"property", cleanText(attributeName)},
                                                          {"id", cleanText(attribute.value())}}));
                continue;
            }
            std::string& stereotype = elements_.at(id).stereotype;
            stereotype += (stereotype.empty() ? "" : ", ") + name;
        }
        if (hasValues)
            warn(message("import.tagged_values", {{"name", name}}));
    }

    pugi::xml_document document_;
    std::vector<XmiMessage> warnings_;
    std::string uml_ = "uml"; // prefix
    std::string id_, idRef_, type_; // attribute names, with the prefix of the file

    std::unordered_map<std::string, ElementId> ids_; // all in the file; empty: not imported
    std::unordered_set<std::size_t> duplicates_;
    std::unordered_set<std::size_t> handled_; // nodes that were imported or reported
    std::vector<pugi::xml_node> applications_;

    ElementId root_;
    ElementId rootBefore_; // its id while reading, which its annotations are stored under
    std::unordered_map<std::string, pugi::xml_node> nodes_;
    std::vector<pugi::xml_node> events_;
    std::unordered_set<std::size_t> used_; // events and constraints that were read
    std::map<ElementId, Element> elements_;
    std::vector<ElementId> predefined_;
    std::deque<ElementInput> inputs_; // in document order; addresses are stable
    std::unordered_map<ElementId, const ElementInput*> inputOf_;
};

// --- ElementInput -----------------------------------------------------------------------

Element& ElementInput::element(ElementId id) { return reader_.element(id); }

std::optional<std::string> ElementInput::annotationOf(ElementId id, const char* key) const {
    return reader_.annotationOf(id, key);
}

void ElementInput::warn(XmiMessage finding) { reader_.warn(std::move(finding)); }

void ElementInput::consume(pugi::xml_node part) { reader_.consume(part); }

std::string ElementInput::typeOf(pugi::xml_node part) const { return reader_.typeOf(part); }

pugi::xml_node ElementInput::nodeWithId(const std::string& id) const { return reader_.nodeWithId(id); }

std::string ElementInput::linkOf(pugi::xml_node part, const char* feature) const {
    if (const pugi::xml_attribute attribute = part.attribute(feature))
        return attribute.value();
    return part.child(feature).attribute(reader_.idRefAttribute().c_str()).value();
}

ElementId ElementInput::referenceById(const std::string& id, const char* feature, KindFilter allowed) {
    std::vector<ElementId> result;
    addReference(result, feature, id, false, allowed);
    return result.empty() ? ElementId{} : result.front();
}

std::string ElementInput::clean(std::string_view text) { return reader_.clean(text, element(id_)); }

void ElementInput::report(pugi::xml_node part) {
    if (!reader_.isHandled(part))
        reader_.reportSkipped(part, "import.unsupported");
}

void ElementInput::invalid(const char* property, std::string_view value) {
    warn(message("import.invalid_value",
                 {{"name", reader_.label(element(id_))}, {"property", property}, {"value", cleanText(value)}}));
}

std::optional<std::string> ElementInput::text(const char* name) {
    use(name);
    if (const pugi::xml_attribute attribute = node_.attribute(name))
        return reader_.clean(attribute.value(), element(id_));
    std::optional<std::string> result;
    for (const pugi::xml_node child : node_.children(name)) { // several bodies become lines
        if (result)
            *result += '\n';
        else
            result.emplace();
        *result += reader_.clean(child.child_value(), element(id_));
    }
    return result;
}

bool ElementInput::flag(const char* name, bool usual) {
    const std::optional<std::string> value = text(name);
    if (!value)
        return usual;
    if (*value == "true" || *value == "1")
        return true;
    if (*value != "false" && *value != "0") {
        invalid(name, *value);
        return usual;
    }
    return false;
}

void ElementInput::addReference(std::vector<ElementId>& result, const char* feature, const std::string& target,
                                bool external, KindFilter allowed) {
    ElementId id;
    const char* problem = nullptr;
    if (external) {
        if (const std::optional<std::string> name = XmiDialect::primitiveFromHref(target))
            id = reader_.predefined(*name);
        else
            problem = "import.reference_external";
    } else if (const std::optional<ElementId> found = reader_.findId(target)) {
        id = *found;
        if (!id)
            problem = "import.reference_skipped";
    } else {
        problem = "import.reference_missing";
    }
    if (!problem && !allowed(element(id).kind))
        problem = "import.reference_wrong_kind";
    if (!problem)
        result.push_back(id);
    else
        warn(message(problem, {{"name", reader_.label(element(id_))},
                               {"property", feature},
                               {"id", cleanText(target)}}));
}

std::vector<ElementId> ElementInput::references(const char* feature, KindFilter allowed) {
    use(feature);
    std::vector<ElementId> result;
    if (const pugi::xml_attribute attribute = node_.attribute(feature)) {
        const std::string all = attribute.value();
        if (reader_.findId(all)) { // some tools have ids with spaces
            addReference(result, feature, all, false, allowed);
        } else {
            for (const std::string& id : split(all))
                addReference(result, feature, id, false, allowed);
        }
    }
    for (const pugi::xml_node child : node_.children(feature)) {
        if (const pugi::xml_attribute local = child.attribute(reader_.idRefAttribute().c_str())) {
            addReference(result, feature, local.value(), false, allowed);
        } else if (const pugi::xml_attribute href = child.attribute("href")) {
            const std::string address = href.value();
            const bool inside = address.starts_with('#');
            addReference(result, feature, inside ? address.substr(1) : address, !inside, allowed);
        } else if (!reader_.isHandled(child)) {
            reader_.reportSkipped(child, "import.unsupported");
        }
    }
    return result;
}

ElementId ElementInput::reference(const char* feature, KindFilter allowed) {
    const std::vector<ElementId> all = references(feature, allowed);
    if (all.size() > 1)
        warn(message("import.only_first", {{"name", reader_.label(element(id_))},
                                           {"property", feature},
                                           {"count", std::to_string(all.size())}}));
    return all.empty() ? ElementId{} : all.front();
}

std::optional<std::string> ElementInput::value(const char* feature) {
    const pugi::xml_node child = node_.child(feature);
    if (!child || reader_.isHandled(child))
        return std::nullopt;
    std::optional<std::string> result = valueOf(child);
    if (!result)
        return std::nullopt; // left over, therefore reported
    use(feature);
    for (pugi::xml_node extra = child.next_sibling(feature); extra; extra = extra.next_sibling(feature))
        report(extra);
    return result;
}

std::optional<std::string> ElementInput::valueOf(pugi::xml_node child) {
    if (!child)
        return std::nullopt;
    const std::string type = reader_.typeOf(child);
    const pugi::xml_attribute attribute = child.attribute("value");
    const pugi::xml_node nested = child.child("value");
    std::optional<std::string> result;
    if (attribute || nested)
        result = attribute ? attribute.value() : nested.child_value();
    else if (type == "LiteralInteger" || type == "LiteralUnlimitedNatural" || type == "LiteralReal")
        result = "0"; // the defaults of UML are left out by many tools
    else if (type == "LiteralBoolean")
        result = "false";
    else if (type == "LiteralString")
        result = "";
    else if (type == "LiteralNull")
        result = "null";
    else if (type == "OpaqueExpression") {
        if (const pugi::xml_attribute body = child.attribute("body")) {
            result = body.value();
        } else {
            for (const pugi::xml_node line : child.children("body"))
                result = (result ? *result + '\n' : "") + line.child_value();
        }
    }
    if (!result)
        return std::nullopt;
    consume(child);
    const std::string feature = child.name();
    for (const pugi::xml_attribute extra : child.attributes()) {
        const std::string_view name = extra.name();
        if (name != "value" && name != "body" && name.find(':') == std::string_view::npos && *extra.value())
            warn(message("import.property_lost", {{"name", reader_.label(element(id_))},
                                                  {"property", feature + ("." + cleanText(name))},
                                                  {"value", cleanText(extra.value())}}));
    }
    for (const pugi::xml_node extra : child.children())
        if (extra.type() == pugi::node_element && std::string_view(extra.name()) != "value" &&
            std::string_view(extra.name()) != "body")
            reader_.reportSkipped(extra, "import.unsupported");
    return reader_.clean(*result, element(id_));
}

void ElementInput::reportLeftovers() {
    const Element& own = element(id_);
    for (const pugi::xml_attribute attribute : node_.attributes()) {
        const std::string_view name = attribute.name();
        const std::string_view value = attribute.value();
        // Attributes with a prefix belong to XMI or XML. "false" and nothing are
        // the defaults of almost every property of UML.
        if (name.find(':') != std::string_view::npos || name == "xmlns" || value.empty() || value == "false" ||
            isUsed(name) || XmiDialect::isRedundantAttribute(name))
            continue;
        warn(message("import.property_lost", {{"name", reader_.label(own)},
                                              {"property", cleanText(name)},
                                              {"value", cleanText(value)}}));
    }
    for (const pugi::xml_node child : node_.children())
        if (child.type() == pugi::node_element && !XmiDialect::isAnnotation(child) && !isUsed(child.name()) &&
            !XmiDialect::isRedundantAttribute(child.name()) && !reader_.isHandled(child))
            reader_.reportSkipped(child, "import.unsupported");
    for (const std::string& source : annotations_.unknown)
        warn(message("import.annotation_lost", {{"name", reader_.label(own)}, {"source", cleanText(source)}}));
    for (const auto& [name, value] : annotations_.own) {
        static constexpr const char* kKnown[] = {key::stereotype, key::name,  key::visibility, key::navigability,
                                                 key::owner,      key::index, key::role,       key::primitives,
                                                 key::layout,     key::ids,   key::order,      key::context,
                                                 key::specifies,  key::operation, key::body,   key::parameter,
                                                 key::replyTo};
        if (std::ranges::find(kKnown, name) == std::end(kKnown))
            warn(message("import.annotation_lost",
                         {{"name", reader_.label(own)}, {"source", "KUmlDesigner:" + cleanText(name)}}));
    }
}

} // namespace

} // namespace xmi

XmiImportResult importXmi(const std::string& text) { return xmi::Reader(text).run(); }

} // namespace kuml
