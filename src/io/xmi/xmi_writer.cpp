#include "io/xmi/xmi_codec.h"
#include "io/xmi/xmi_layout.h"
#include "io/xmi/xmi_support.h"

#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace kuml {

namespace xmi {

namespace {

class Writer final : public Output {
public:
    Writer(const Project& project, const XmiExportOptions& options)
        : project_(project), options_(options), dialect_(options.variant) {}

    XmiExportResult run() {
        if (project_.get(project_.root()).kind != ElementKind::Package)
            throw std::runtime_error("the root element of the project is not a package");
        findPredefined();
        place(project_.root(), {}, 0);
        // The ends must be placed first, because they decide where these go.
        for (std::size_t i = 0; i < relationships_.size(); ++i)
            placeRelationship(project_.get(relationships_[i]));
        collectContent();
        assignIds();

        pugi::xml_document document;
        pugi::xml_node model = dialect_.createModel(document);
        write(project_.get(project_.root()), model);
        for (const pugi::xml_node node : packaged_.children())
            model.append_copy(node);
        std::ostringstream stream;
        document.save(stream, "  ", pugi::format_default, pugi::encoding_utf8);
        return {stream.str(), std::move(warnings_)};
    }

    // --- Output ---------------------------------------------------------------

    const Project& project() const override { return project_; }
    const XmiDialect& dialect() const override { return dialect_; }
    void warn(XmiMessage finding) override { warnings_.push_back(std::move(finding)); }
    std::string idOf(ElementId target, const char* property) override {
        if (const auto it = ids_.find(target); it != ids_.end())
            return it->second;
        lost(target, property);
        return {};
    }

    std::string partId(const std::string& part) override { return uniqueId(ids_.at(current_->id) + '_' + part); }

    pugi::xml_node packaged(const char* umlType, const std::string& id) override {
        pugi::xml_node node = packaged_.append_child("packagedElement");
        node.append_attribute("xmi:type") = (std::string("uml:") + umlType).c_str();
        node.append_attribute("xmi:id") = id.c_str();
        return node;
    }

    std::vector<ElementId> partitionsOf(ElementId node) override {
        if (!partitions_) {
            partitions_.emplace();
            for (const auto& [id, place] : places_)
                if (const auto* data = project_.get(id).tryAs<PartitionData>())
                    for (const ElementId member : data->nodes)
                        if (std::vector<ElementId>& list = (*partitions_)[member];
                            list.empty() || list.back() != id)
                            list.push_back(id);
        }
        const auto it = partitions_->find(node);
        return it == partitions_->end() ? std::vector<ElementId>{} : it->second;
    }

    void annotate(const char* key, std::string value) override { annotation_.emplace_back(key, clean(value)); }

    void text(pugi::xml_node node, const char* name, std::string_view value) override {
        const std::string cleaned = clean(value);
        // Long text reads better as an element, but a parser would turn a
        // carriage return there into a line feed.
        if (std::string_view(name) == "body" && cleaned.find('\r') == std::string::npos)
            node.append_child(name).text() = cleaned.c_str();
        else
            node.append_attribute(name) = cleaned.c_str();
    }

    void references(pugi::xml_node node, const char* feature, std::span<const ElementId> targets) override {
        std::vector<ElementId> valid;
        bool external = false;
        for (const ElementId id : targets) {
            if (ids_.contains(id) || predefined_.contains(id)) {
                valid.push_back(id);
                external = external || predefined_.contains(id);
            } else {
                lost(id, feature);
            }
        }
        if (valid.empty())
            return;
        if (!external) {
            std::string list;
            for (const ElementId id : valid)
                list += (list.empty() ? "" : " ") + ids_.at(id);
            node.append_attribute(feature) = list.c_str();
            return;
        }
        for (const ElementId id : valid) { // keeps the order of local and external targets
            pugi::xml_node child = node.append_child(feature);
            if (predefined_.contains(id)) {
                child.append_attribute("xmi:type") = "uml:PrimitiveType";
                child.append_attribute("href") = dialect_.primitiveHref(project_.get(id).name).c_str();
            } else {
                child.append_attribute("xmi:idref") = ids_.at(id).c_str();
            }
        }
    }

    pugi::xml_node value(pugi::xml_node node, const char* feature, const char* umlType,
                         std::string_view value) override {
        pugi::xml_node child = node.append_child(feature);
        child.append_attribute("xmi:type") = (std::string("uml:") + umlType).c_str();
        child.append_attribute("xmi:id") = partId(feature).c_str();
        text(child, "value", value);
        return child;
    }

private:
    struct Place {
        ElementId parent; // in the file
        int depth = 0;
    };

    std::string label(const Element& element) const {
        if (!element.name.empty())
            return element.name;
        if (const auto* ends = element.tryAs<RelationshipData>()) {
            const Element* source = project_.find(ends->source);
            const Element* target = project_.find(ends->target);
            return (source ? source->name : "?") + " - " + (target ? target->name : "?");
        }
        const Element* owner = project_.find(element.owner);
        return owner ? owner->name + "::" : std::string("?");
    }

    void lost(ElementId id, const char* property) {
        const Element* target = project_.find(id);
        warn(message("export.reference_lost", {{"name", label(*current_)},
                                               {"property", property},
                                               {"target", target ? label(*target) : "?"}}));
    }

    std::string clean(std::string_view text) {
        std::string result = cleanText(text);
        if (result != text)
            warn(message("export.text_repaired", {{"name", current_ ? cleanText(label(*current_)) : ""}}));
        return result;
    }

    // --- Planning: what goes where ----------------------------------------------

    // Untouched predefined types are not part of the file; they are referred to
    // in the standard library.
    void findPredefined() {
        std::set<ElementId> specialised;
        for (const auto& [id, element] : project_.elements())
            if (element.kind == ElementKind::Generalization)
                specialised.insert(element.as<RelationshipData>().source);
        std::set<std::string> names(std::begin(kPredefined), std::end(kPredefined));
        for (const ElementId id : project_.get(project_.root()).children) {
            const Element& type = project_.get(id);
            if (type.kind != ElementKind::PrimitiveType || specialised.contains(id) || !names.contains(type.name))
                continue;
            Element plain;
            plain.id = id;
            plain.kind = type.kind;
            plain.owner = type.owner;
            plain.name = type.name;
            plain.data = defaultData(type.kind);
            if (type != plain)
                continue;
            names.erase(type.name);
            predefined_.insert(id);
            predefinedList_ += (predefinedList_.empty() ? "" : " ") + type.name;
        }
    }

    void skip(const Element& element, const char* reason) {
        std::size_t nested = 0;
        std::vector<ElementId> open = element.children;
        while (!open.empty()) {
            const Element& child = project_.get(open.back());
            open.pop_back();
            ++nested;
            open.insert(open.end(), child.children.begin(), child.children.end());
        }
        warn(message(reason, {{"kind", kindName(element.kind)},
                              {"name", label(element)},
                              {"count", std::to_string(nested)}}));
    }

    // Places an element and what it contains, except for relationships.
    void place(ElementId top, ElementId parent, int depth) {
        places_[top] = {parent, depth};
        std::vector<ElementId> open{top};
        while (!open.empty()) {
            const Element& owner = project_.get(open.back());
            open.pop_back();
            const int below = places_.at(owner.id).depth + 1;
            for (const ElementId id : owner.children) {
                const Element& child = project_.get(id);
                if (predefined_.contains(id))
                    continue;
                if (!codecFor(child.kind)) {
                    skip(child, "export.unsupported");
                } else if (isPlacedByEnd(child.kind)) {
                    relationships_.push_back(id);
                } else if (!containmentRole(owner.kind, child.kind)) {
                    skip(child, "export.wrong_owner");
                } else if (below > kMaxDepth) {
                    skip(child, "export.too_deep");
                } else {
                    places_[id] = {owner.id, below};
                    open.push_back(id);
                }
            }
        }
    }

    void placeRelationship(const Element& element) {
        ElementId home = element.owner;
        if (element.kind == ElementKind::Dependency) { // a PackageableElement (7.8.4)
            while (project_.get(home).kind != ElementKind::Package)
                home = project_.get(home).owner;
        } else { // contained in its source: the specific or the implementing classifier
            const auto* extend = element.tryAs<ExtendData>();
            home = extend ? extend->source : element.as<RelationshipData>().source;
            if (!places_.contains(home) || !containmentRole(project_.get(home).kind, element.kind)) {
                skip(element, "export.no_source");
                return;
            }
        }
        const int depth = places_.at(home).depth + 1;
        if (depth > kMaxDepth)
            skip(element, "export.too_deep");
        else
            place(element.id, home, depth);
    }

    void collectContent() {
        for (const auto& [id, place] : places_)
            for (const ElementId child : project_.get(id).children)
                if (const auto it = places_.find(child); it != places_.end() && it->second.parent == id)
                    content_[id].push_back(child);
        // After them those that the model keeps somewhere else, with a note
        // about their real position.
        for (const ElementId id : relationships_) {
            const auto it = places_.find(id);
            if (it != places_.end() && it->second.parent != project_.get(id).owner)
                content_[it->second.parent].push_back(id);
        }
    }

    // Keeps imported ids. Generated ones avoid them.
    void assignIds() {
        for (const auto& [id, place] : places_) {
            const Element& element = project_.get(id);
            const std::string& wanted = element.externalId;
            if (wanted.empty())
                continue;
            if (wanted.find_first_of(" \t\r\n") == std::string::npos && cleanText(wanted) == wanted &&
                usedIds_.insert(wanted).second)
                ids_[id] = wanted;
            else
                warn(message("export.id_changed", {{"name", label(element)}, {"id", cleanText(wanted)}}));
        }
        for (const auto& [id, place] : places_)
            if (!ids_.contains(id))
                ids_[id] = uniqueId("_k" + std::to_string(id.value));
    }

    std::string uniqueId(const std::string& wanted) {
        std::string id = wanted;
        for (int i = 2; !usedIds_.insert(id).second; ++i)
            id = wanted + '.' + std::to_string(i);
        return id;
    }

    // --- Writing ----------------------------------------------------------------

    // The recursion is limited by kMaxDepth.
    void write(const Element& element, pugi::xml_node node) {
        current_ = &element;
        const Codec& codec = *codecFor(element.kind);
        const bool isRoot = element.id == project_.root();
        node.append_attribute("xmi:type") = (std::string("uml:") + (isRoot ? "Model" : codec.umlType)).c_str();
        node.append_attribute("xmi:id") = ids_.at(element.id).c_str();

        const auto common = [&](const char* name, std::string value) {
            if (isNamed(element.kind))
                text(node, name, value);
            else
                annotate(name, std::move(value));
        };
        if (!element.name.empty())
            common(key::name, element.name);
        if (element.visibility != Visibility::Public)
            common(key::visibility, toText(element.visibility));
        if (!element.stereotype.empty())
            annotate(key::stereotype, element.stereotype);
        if (places_.at(element.id).parent != element.owner)
            annotateOwner(element);
        if (isRoot)
            annotateModel();
        codec.write(*this, element, node);
        if (!element.documentation.empty())
            writeDocumentation(element, node);
        if (!annotation_.empty())
            dialect_.writeAnnotation(node, partId("kuml"), annotation_);
        annotation_.clear();

        if (const auto it = content_.find(element.id); it != content_.end())
            for (const ElementId id : it->second) {
                const Element& child = project_.get(id);
                write(child, node.append_child(containmentRole(element.kind, child.kind)));
            }
    }

    void annotateOwner(const Element& element) {
        const Element& owner = project_.get(element.owner);
        if (!canOwnRelationships(owner.kind)) {
            warn(message("export.owner_changed", {{"kind", kindName(element.kind)}, {"name", label(element)}}));
            return;
        }
        auto [it, inserted] = positions_.try_emplace(owner.id);
        if (inserted) {
            std::size_t next = 0;
            for (const ElementId id : owner.children)
                if (places_.contains(id))
                    it->second[id] = next++;
        }
        annotate(key::owner, ids_.at(owner.id));
        annotate(key::index, std::to_string(it->second.at(element.id)));
    }

    void annotateModel() {
        if (predefinedList_ != kPredefinedList)
            annotate(key::primitives, predefinedList_);
        if (!options_.includeLayout)
            return;
        std::map<ElementId, std::string> predefined;
        for (const ElementId id : predefined_)
            predefined[id] = project_.get(id).name;
        annotate(key::ids, idMapText(ids_, predefined, project_));
        std::string order;
        for (const ElementId id : project_.get(project_.root()).children)
            order += (order.empty() ? "" : " ") + std::to_string(id.value);
        annotate(key::order, order);
        annotate(key::layout, layoutText(project_, warnings_));
    }

    void writeDocumentation(const Element& element, pugi::xml_node node) {
        pugi::xml_node comment = node.append_child("ownedComment");
        const std::string id = partId("documentation");
        comment.append_attribute("xmi:type") = "uml:Comment";
        comment.append_attribute("xmi:id") = id.c_str();
        comment.append_attribute("annotatedElement") = ids_.at(element.id).c_str();
        text(comment, "body", element.documentation);
        dialect_.writeAnnotation(comment, uniqueId(id + "_kuml"), {{key::role, "documentation"}});
    }

    const Project& project_;
    XmiExportOptions options_;
    XmiDialect dialect_;
    std::vector<XmiMessage> warnings_;

    std::set<ElementId> predefined_;
    std::string predefinedList_;
    std::map<ElementId, Place> places_; // every element that is exported
    std::vector<ElementId> relationships_;
    std::map<ElementId, std::vector<ElementId>> content_;
    std::map<ElementId, std::map<ElementId, std::size_t>> positions_;
    std::map<ElementId, std::string> ids_;
    std::set<std::string> usedIds_;

    const Element* current_ = nullptr;
    Annotation annotation_; // of the current element
    pugi::xml_document packaged_;
    std::optional<std::map<ElementId, std::vector<ElementId>>> partitions_; // by node
};

} // namespace

} // namespace xmi

XmiExportResult exportXmi(const Project& project, const XmiExportOptions& options) {
    return xmi::Writer(project, options).run();
}

} // namespace kuml
