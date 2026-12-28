#include "ui/dialogs/form.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "core/query/query.h"
#include "i18n/translator.h"
#include "ui/panels/selecting.h"
#include "ui/theme/widgets.h"

#include <imgui_stdlib.h>

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace kuml {

namespace {

float em(float count) { return ImGui::GetFontSize() * count; }

ElementId nearestPackage(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->kind == ElementKind::Package)
            return e->id;
    return project.root();
}

void wrapped(const std::string& text) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
}

// Continues the line if `width` still fits into it.
void continueLine(float width, float right) {
    const float after = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width;
    if (after <= right)
        ImGui::SameLine();
}

float buttonWidth(const char* text) { return ImGui::CalcTextSize(text).x + ImGui::GetStyle().FramePadding.x * 2.0f; }

} // namespace

bool matchesFilter(const std::string& text, const std::string& filter) {
    // Lower case for ASCII, Latin-1 and the Hungarian letters with double acute,
    // which covers the languages of the program. All other bytes stay as they are.
    const auto lower = [](std::string s) {
        for (std::size_t i = 0; i < s.size(); ++i) {
            const auto c = static_cast<unsigned char>(s[i]);
            if (c >= 'A' && c <= 'Z') {
                s[i] = static_cast<char>(c + 32);
            } else if (i + 1 < s.size() && c >= 0xC3 && c <= 0xC5) {
                const auto d = static_cast<unsigned char>(s[i + 1]);
                if (c == 0xC3 && d >= 0x80 && d <= 0x9E && d != 0x97)
                    s[i + 1] = static_cast<char>(d + 32);
                else if (c == 0xC5 && (d == 0x90 || d == 0xB0))
                    s[i + 1] = static_cast<char>(d + 1);
                ++i;
            }
        }
        return s;
    };
    return lower(text).find(lower(filter)) != std::string::npos;
}

std::string problemText(const UmlTextProblem& problem, const std::string& text) {
    const char* key = "";
    switch (problem.error) {
    case UmlTextError::NameExpected: key = "properties.parse.name"; break;
    case UmlTextError::TypeExpected: key = "properties.parse.type"; break;
    case UmlTextError::DefaultExpected: key = "properties.parse.default"; break;
    case UmlTextError::MultiplicityExpected: key = "properties.parse.multiplicity"; break;
    case UmlTextError::LowerBoundUnlimited: key = "properties.parse.lower_unlimited"; break;
    case UmlTextError::BoundsReversed: key = "properties.parse.reversed"; break;
    case UmlTextError::NumberTooLarge: key = "properties.parse.too_large"; break;
    case UmlTextError::ClosingExpected: key = "properties.parse.closing"; break;
    case UmlTextError::UnexpectedText: key = "properties.parse.unexpected"; break;
    case UmlTextError::UnknownModifier: key = "properties.parse.unknown_modifier"; break;
    case UmlTextError::UnsupportedModifier: key = "properties.parse.unsupported_modifier"; break;
    }
    std::size_t position = 1;
    for (std::size_t i = 0; i < problem.position && i < text.size(); ++i)
        position += (static_cast<unsigned char>(text[i]) & 0xC0U) != 0x80U;
    return tr("properties.parse.at", {{"position", std::to_string(position)},
                                      {"problem", tr(key, {{"text", problem.detail}})}});
}

Form::Form(AppContext& context, Project& project, CommandStack& stack, FormState& state, bool refit)
    : context_(context), project_(project), stack_(stack), state_(state), refit_(refit) {
    // The field disappeared before the user left it, for example because another
    // element was selected.
    if (state_.typing.id && state_.typing.frame + 1 < ImGui::GetFrameCount())
        leaveTyping(false);
}

void Form::change(Change change, std::string mergeKey) {
    changes_.push_back({std::move(change), std::move(mergeKey)});
}

void Form::finish() {
    for (const Queued& queued : std::exchange(changes_, {})) {
        try {
            Transaction tx(project_);
            queued.change(tx);
            if (refit_)
                updateDiagrams(tx, context_.diagramTypes, ImGuiTextMeasurer());
            tx.commit(stack_, "properties.edit", queued.mergeKey);
        } catch (const std::logic_error&) {
            // An earlier change removed what this one needs. The transaction has
            // been rolled back.
            state_.notice = tr("properties.notice.gone");
        }
    }
    state_.labelWidth = wantedLabel_;
    state_.controlWidth = wantedControl_;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        state_.addedByClick = false;
}

// --- Layout ------------------------------------------------------------------

void Form::startGrid() {
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float gap = em(1.0f);
    const float available = std::max(ImGui::GetContentRegionAvail().x, em(4.0f));
    const float needed = state_.labelWidth + spacing + std::max(state_.controlWidth, em(11.0f));
    gridX_ = ImGui::GetCursorPosX();
    column_ = 0;
    stacked_ = needed > available;
    columns_ = std::clamp(static_cast<int>((available + gap) / (needed + gap)), 1, 3);
    cellWidth_ = (available - gap * static_cast<float>(columns_ - 1)) / static_cast<float>(columns_);
}

void Form::section(const char* labelKey) {
    ImGui::Spacing();
    ImGui::SeparatorText(tr(labelKey));
    startGrid();
}

void Form::beginField(const char* labelKey, bool wholeRow) {
    wholeRow_ = wholeRow;
    if (wholeRow || column_ >= columns_)
        column_ = 0;
    const float x = gridX_ + static_cast<float>(column_) * (cellWidth_ + em(1.0f));
    if (column_ > 0) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(x);
    }
    const float width =
        wholeRow ? static_cast<float>(columns_) * (cellWidth_ + em(1.0f)) - em(1.0f) : cellWidth_;
    const char* label = tr(labelKey);
    wantedLabel_ = std::max(wantedLabel_, ImGui::CalcTextSize(label).x);

    ImGui::BeginGroup();
    ImGui::PushID(labelKey);
    if (stacked_) {
        wrapped(label);
        fieldWidth_ = width;
    } else {
        const float offset = state_.labelWidth + ImGui::GetStyle().ItemInnerSpacing.x;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine();
        ImGui::SetCursorPosX(x + offset);
        fieldWidth_ = width - offset;
    }
    // Problems below the field stay inside the cell.
    ImGui::PushTextWrapPos(x + width);
}

void Form::endField() {
    ImGui::PopTextWrapPos();
    ImGui::PopID();
    ImGui::EndGroup();
    column_ = wholeRow_ ? 0 : (column_ + 1) % columns_;
}

void Form::text(const char* labelKey, const TextField& field, bool wholeRow) {
    beginField(labelKey, wholeRow || field.multiline);
    textControl("##text", field, fieldWidth_);
    problemOf("##text");
    endField();
}

void Form::info(const char* labelKey, const std::string& value) {
    beginField(labelKey);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(value.empty() ? "-" : value.c_str());
    endField();
}

void Form::chooser(const char* labelKey, const Chooser& chooser) {
    beginField(labelKey);
    chooserControl("##choice", chooser, fieldWidth_);
    endField();
}

void Form::options(const char* labelKey, std::size_t current, const std::vector<std::string>& names,
                   const std::function<void(std::size_t)>& choose) {
    for (const std::string& name : names)
        needControl(comboWidth(name.c_str()));
    beginField(labelKey);
    if (optionsControl("##option", current, names, fieldWidth_))
        choose(current);
    endField();
}

void Form::flags(const std::vector<Flag>& flags) {
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    column_ = 0;
    bool first = true;
    for (const Flag& flag : flags) {
        const char* label = tr(flag.labelKey);
        const float width =
            ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label).x;
        if (!first)
            continueLine(width, right);
        first = false;
        bool value = flag.value;
        ImGui::PushID(flag.labelKey);
        if (ImGui::Checkbox("##flag", &value))
            change([set = flag.set, value](Transaction& tx) { set(tx, value); });
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        if (ImGui::IsItemClicked()) // the label belongs to the box
            change([set = flag.set, wanted = !flag.value](Transaction& tx) { set(tx, wanted); });
        ImGui::PopID();
    }
}

void Form::hint(const char* key) {
    column_ = 0;
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    wrapped(tr(key));
    ImGui::PopStyleColor();
}

void Form::drawNotice() {
    if (state_.notice.empty())
        return;
    ImGui::PushStyleColor(ImGuiCol_Text, toImGui(severityColor(settings().theme, Severity::Warning)));
    wrapped(state_.notice);
    ImGui::PopStyleColor();
    if (ImGui::SmallButton(tr("properties.notice.dismiss")))
        state_.notice.clear();
}

// --- Text --------------------------------------------------------------------

void Form::textControl(const char* label, const TextField& field, float width) {
    const std::optional<std::string> value = field.read(project_);
    if (!value)
        return;
    fieldWidth_ = width; // problemOf() uses the same width
    const ImGuiID id = ImGui::GetID(label);
    FormState::Typing& typing = state_.typing;
    std::optional<FormState::Rejected>& rejected = state_.rejected;
    if (rejected && rejected->id == id && rejected->before != *value && typing.id != id) {
        state_.notice = tr("properties.notice.changed", {{"text", rejected->text}});
        rejected.reset();
    }
    const bool refused = rejected && rejected->id == id;
    std::string text = typing.id == id ? typing.text : refused ? rejected->text : *value;

    if (state_.focus == id) {
        ImGui::SetKeyboardFocusHere();
        state_.focus = 0;
    }
    if (refused) {
        ImGui::PushStyleColor(ImGuiCol_Border, toImGui(severityColor(settings().theme, Severity::Error)));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.5f);
    }
    bool edited = false;
    if (field.multiline) {
        const ImVec2 size{width, ImGui::GetTextLineHeight() * 3.0f + ImGui::GetStyle().FramePadding.y * 2.0f};
        edited = ImGui::InputTextMultiline(label, &text, size, ImGuiInputTextFlags_WordWrap);
    } else {
        ImGui::SetNextItemWidth(width);
        edited = ImGui::InputTextWithHint(label, field.hint.c_str(), &text);
    }
    if (refused) {
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }

    if (ImGui::IsItemActivated()) {
        if (typing.id && typing.id != id)
            leaveTyping(false); // drawn below this one, so it has not noticed yet
        typing = {id, field, text, *value, "properties." + std::to_string(++state_.sessions), 0, false};
    }
    if (typing.id != id)
        return;
    typing.frame = ImGui::GetFrameCount();
    if (edited)
        typing.text = text;
    if (edited && !field.check && !typing.dropped) {
        if (*value != typing.before) { // changed by someone else while the user types
            typing.dropped = true;
            state_.notice = tr("properties.notice.changed", {{"text", text}});
        } else {
            typing.before = text;
            change([write = field.write, text](Transaction& tx) { write(tx, text, {}); }, typing.mergeKey);
        }
    }
    if (ImGui::IsItemDeactivated()) {
        const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
        leaveTyping(enter);
        if (enter && field.staysFocused && !(rejected && rejected->id == id))
            state_.focus = id;
    }
}

void Form::leaveTyping(bool byEnter) {
    const FormState::Typing typing = std::exchange(state_.typing, {});
    if (!typing.field.check || typing.dropped)
        return;
    submit(typing.id, typing.field, typing.text, typing.before);
    if (!byEnter && typing.text != typing.before && ImGui::IsMouseDown(ImGuiMouseButton_Left))
        state_.addedByClick = true;
}

void Form::submit(ImGuiID id, const TextField& field, const std::string& text, const std::string& before) {
    if (state_.rejected && state_.rejected->id == id)
        state_.rejected.reset();
    if (text == before)
        return;
    const std::optional<std::string> now = field.read(project_);
    if (now != before) {
        state_.notice = tr("properties.notice.changed", {{"text", text}});
        return;
    }
    FormState::Rejected rejected{id, field, text, before, field.check(text), {}, {}, {}};
    if (rejected.problem.empty() && field.openTypes)
        rejected.types = field.openTypes(project_, text);
    if (!rejected.problem.empty() || !rejected.types.empty()) {
        state_.rejected = std::move(rejected);
        return;
    }
    change([write = field.write, text](Transaction& tx) { write(tx, text, {}); });
}

void Form::problemOf(const char* label) {
    if (!state_.rejected || state_.rejected->id != ImGui::GetID(label))
        return;
    FormState::Rejected& rejected = *state_.rejected;
    ImGui::PushID("problem");
    if (!rejected.problem.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, toImGui(severityColor(settings().theme, Severity::Error)));
        ImGui::TextUnformatted(rejected.problem.c_str()); // wraps at the edge of the cell
        ImGui::PopStyleColor();
    }
    drawOpenTypes(rejected);
    if (ImGui::SmallButton(tr("properties.revert"))) {
        state_.rejected.reset();
    } else if (!rejected.types.empty() &&
               rejected.answers.size() + rejected.newTypes.size() == rejected.types.size()) {
        change([rejected](Transaction& tx) {
            if (rejected.field.read(tx.project()) != rejected.before)
                throw std::invalid_argument("changed meanwhile");
            TypeAnswers answers = rejected.answers;
            const ElementId package = nearestPackage(tx.project(), rejected.field.element);
            for (const auto& [name, kind] : rejected.newTypes)
                answers[name] = tx.create(kind, package, name).id;
            rejected.field.write(tx, rejected.text, answers);
        });
        state_.rejected.reset();
    }
    ImGui::PopID();
}

void Form::drawOpenTypes(FormState::Rejected& rejected) {
    const float right = ImGui::GetCursorScreenPos().x + std::max(fieldWidth_, em(8.0f));
    for (const OpenType& open : rejected.types) {
        if (rejected.answers.contains(open.name) || rejected.newTypes.contains(open.name))
            continue;
        ImGui::PushID(open.name.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, toImGui(severityColor(settings().theme, Severity::Warning)));
        ImGui::TextUnformatted(tr(open.candidates.empty() ? "properties.type.unknown" : "properties.type.ambiguous",
                                  {{"name", open.name}})
                                   .c_str());
        ImGui::PopStyleColor();
        Chooser chooser;
        chooser.allowNone = false;
        chooser.choices = [this, &open] {
            std::vector<Choice> choices;
            const auto add = [&](const Element& e) {
                choices.push_back({e.id, e.name, qualifiedName(project_, e.owner)});
            };
            for (const ElementId id : open.candidates)
                add(project_.get(id));
            if (choices.empty())
                for (const auto& [id, element] : project_.elements())
                    if (isTypeKind(element.kind))
                        add(element);
            return choices;
        };
        chooser.choose = [&rejected, &open](ElementId id) { rejected.answers[open.name] = id; };
        chooserControl("##answer", chooser, std::min(em(11.0f), right - ImGui::GetCursorScreenPos().x));
        if (open.candidates.empty())
            for (const auto& [key, kind] : {std::pair{"properties.type.create_class", ElementKind::Class},
                                            std::pair{"properties.type.create_data_type", ElementKind::DataType}}) {
                continueLine(buttonWidth(tr(key)), right);
                if (ImGui::Button((std::string(tr(key)) + "###" + key).c_str()))
                    rejected.newTypes[open.name] = kind;
            }
        ImGui::PopID();
    }
}

// --- Choices -----------------------------------------------------------------

bool Form::optionsControl(const char* id, std::size_t& current, const std::vector<std::string>& names, float width) {
    bool changed = false;
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo(id, current < names.size() ? names[current].c_str() : "")) {
        for (std::size_t i = 0; i < names.size(); ++i)
            if (ImGui::Selectable((names[i] + "###" + std::to_string(i)).c_str(), i == current) && i != current) {
                current = i;
                changed = true;
            }
        ImGui::EndCombo();
    }
    return changed;
}

void Form::chooserControl(const char* id, const Chooser& chooser, float width) {
    const std::string name = displayName(project_, chooser.current);
    const Element* current = project_.find(chooser.current);
    const std::string preview = !chooser.current ? tr(chooser.allowNone ? "properties.none" : "properties.choose")
                                : !current       ? tr("properties.missing")
                                : name.empty()   ? typeName(current->kind)
                                                 : name;
    ImGui::SetNextItemWidth(width);
    ImGui::SetNextWindowSizeConstraints({em(14.0f), 0}, {em(40.0f), em(26.0f)});
    const bool open = ImGui::BeginCombo(id, preview.c_str());
    if (!open && current && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("%s", qualifiedName(project_, chooser.current).c_str());
    if (!open)
        return;
    drawSearch(chooser);
    ImGui::EndCombo();
}

void Form::drawSearch(const Chooser& chooser) {
    FormState::Search& search = state_.search;
    if (ImGui::IsWindowAppearing()) {
        search = {chooser.choices(), {}, false, {}, {}};
        std::ranges::sort(search.choices, [](const Choice& a, const Choice& b) {
            return std::tie(a.name, a.place, a.id) < std::tie(b.name, b.place, b.id);
        });
        ImGui::SetKeyboardFocusHere();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) // ImGui does this only with keyboard navigation
        ImGui::CloseCurrentPopup();
    // As wide as the longest entry, so that the list does not jump while typing.
    const float gap = em(1.0f);
    float width = std::max(em(13.0f), ImGui::CalcItemWidth());
    for (const Choice& c : search.choices)
        width = std::max(width, ImGui::CalcTextSize(c.name.c_str()).x + gap + ImGui::CalcTextSize(c.place.c_str()).x +
                                    ImGui::GetStyle().ScrollbarSize);
    width = std::min(width, em(38.0f));

    if (search.creating) {
        ImGui::TextUnformatted(tr(chooser.createKey));
        ImGui::SetNextItemWidth(width);
        const bool enter = ImGui::InputTextWithHint("##new", chooser.createHint.c_str(), &search.text,
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
        if (!search.problem.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, toImGui(severityColor(settings().theme, Severity::Error)));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
            ImGui::TextUnformatted(search.problem.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        if (accentButton(settings(), (std::string(tr("properties.create")) + "###create").c_str()) || enter) {
            search.problem = chooser.create(search.text);
            if (search.problem.empty())
                ImGui::CloseCurrentPopup();
        }
        return;
    }

    ImGui::SetNextItemWidth(width);
    const bool enter =
        ImGui::InputTextWithHint("##filter", tr("properties.search"), &search.filter, ImGuiInputTextFlags_EnterReturnsTrue);
    std::vector<const Choice*> shown;
    for (const Choice& c : search.choices)
        if (matchesFilter(c.name + " " + c.place, search.filter))
            shown.push_back(&c);

    ElementId chosen;
    bool done = false;
    if (enter && !shown.empty() && !search.filter.empty()) {
        chosen = shown.front()->id;
        done = true;
    }
    const float rows = std::clamp(static_cast<float>(shown.size()) + (chooser.allowNone ? 1.0f : 0.0f), 1.0f, 10.0f);
    if (ImGui::BeginChild("list", {width, rows * ImGui::GetTextLineHeightWithSpacing()})) {
        if (chooser.allowNone && search.filter.empty() &&
            ImGui::Selectable((std::string(tr("properties.none")) + "###none").c_str(), !chooser.current))
            done = true;
        if (shown.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            wrapped(tr(search.choices.empty() && !chooser.emptyKey.empty() ? chooser.emptyKey : "properties.no_match"));
            ImGui::PopStyleColor();
        }
        for (const Choice* c : shown) {
            ImGui::PushID(std::to_string(c->id.value).c_str());
            if (ImGui::Selectable("##choice", c->id == chooser.current)) {
                chosen = c->id;
                done = true;
            }
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::TextUnformatted(c->name.empty() ? "-" : c->name.c_str());
            if (!c->place.empty()) {
                ImGui::SameLine(0.0f, gap);
                ImGui::TextDisabled("%s", c->place.c_str());
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    if (chooser.create) {
        ImGui::Separator();
        if (ImGui::Selectable((std::string(tr(chooser.createKey)) + "###new").c_str(), false,
                              ImGuiSelectableFlags_NoAutoClosePopups)) {
            search.creating = true;
            search.text = search.filter;
        }
    }
    if (done) {
        if (chosen != chooser.current)
            chooser.choose(chosen);
        ImGui::CloseCurrentPopup();
    }
}

} // namespace kuml
