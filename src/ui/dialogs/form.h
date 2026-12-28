#pragma once

// The input fields that the Properties panel and the popup editor share. A form
// reads the project while it draws and changes it only at the end, so nothing
// it has already read becomes invalid in between.

#include "core/query/uml_text.h"
#include "ui/app_context.h"

#include <imgui.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

// A line or block of text. The functions outlive the frame, as a field may lose
// the focus by disappearing: they must capture ids, never references.
struct TextField {
    ElementId element; // new types are created near it
    // The value in the project; empty if it does not exist any more.
    std::function<std::optional<std::string>(const Project&)> read;
    std::function<void(Transaction&, const std::string&, const TypeAnswers&)> write;
    // Without a check every keystroke is written, all together as one undo step.
    // With one the text is written when the user has finished it, and only if
    // the check returns no (translated) problem.
    std::function<std::string(const std::string&)> check;
    // Type names in a checked text that the user has to explain first.
    std::function<std::vector<OpenType>(const Project&, const std::string&)> openTypes;
    std::string hint;
    bool multiline = false;
    bool staysFocused = false; // after Enter, for typing several entries
};

struct Choice {
    ElementId id;
    std::string name;
    std::string place; // shown dimmed: the package or class it belongs to
};

// A combo box with a search field.
struct Chooser {
    ElementId current;
    std::function<std::vector<Choice>()> choices; // called when the list opens
    std::function<void(ElementId)> choose;
    bool allowNone = true;
    std::string emptyKey; // what the list says if there are no choices
    // "New operation...": creates from a text and returns a translated problem.
    std::string createKey;
    std::string createHint;
    std::function<std::string(const std::string&)> create;
};

// What a form remembers between frames.
struct FormState {
    struct Typing { // the text field that has the focus
        ImGuiID id = 0;
        TextField field;
        std::string text;
        std::string before; // the value the user is replacing
        std::string mergeKey;
        int frame = 0; // last drawn
        bool dropped = false;
    };
    struct Rejected { // a text that cannot be written as it is
        ImGuiID id = 0;
        TextField field;
        std::string text;
        std::string before;
        std::string problem;
        std::vector<OpenType> types;
        TypeAnswers answers;
        std::map<std::string, ElementKind> newTypes;
    };
    struct Search { // the open chooser
        std::vector<Choice> choices;
        std::string filter;
        bool creating = false;
        std::string text;
        std::string problem;
    };

    Typing typing;
    std::optional<Rejected> rejected;
    Search search;
    std::set<ElementId> expanded; // list entries that show their details
    std::string notice;           // translated; shown until dismissed
    ImGuiID focus = 0;            // the text field that gets the focus next
    unsigned sessions = 0;        // of typing, for the merge keys
    bool addedByClick = false;    // leaving the field above a button did its work already
    float labelWidth = 0;         // measured in the previous frame
    float controlWidth = 0;
};

class Form {
public:
    // Changes go to `project`, which may be a copy. `refit` adapts the nodes on
    // the diagrams to their new text.
    Form(AppContext& context, Project& project, CommandStack& stack, FormState& state, bool refit);
    // Applies the changes. Nothing may be drawn with this form afterwards.
    void finish();

    const Project& project() const { return project_; }
    const Settings& settings() const { return context_.settings; }
    FormState& state() { return state_; }

    using Change = std::function<void(Transaction&)>;
    void change(Change change, std::string mergeKey = {});

    // --- Layout: labelled fields side by side, as many as fit ---
    void startGrid();
    void section(const char* labelKey); // a title, then a new grid
    void beginField(const char* labelKey, bool wholeRow = false);
    void endField();
    float controlWidth() const { return fieldWidth_; } // inside beginField()

    void text(const char* labelKey, const TextField& field, bool wholeRow = false);
    void info(const char* labelKey, const std::string& value);
    void chooser(const char* labelKey, const Chooser& chooser);
    void options(const char* labelKey, std::size_t current, const std::vector<std::string>& names,
                 const std::function<void(std::size_t)>& choose);
    struct Flag {
        const char* labelKey;
        bool value;
        std::function<void(Transaction&, bool)> set;
    };
    void flags(const std::vector<Flag>& flags);
    void hint(const char* key);

    // --- Without a label, `width` pixels wide ---
    void textControl(const char* id, const TextField& field, float width);
    void chooserControl(const char* id, const Chooser& chooser, float width);
    bool optionsControl(const char* id, std::size_t& current, const std::vector<std::string>& names, float width);
    // The problem of the text field `id`, below it. Call it in the same ID scope.
    void problemOf(const char* id);

    void drawNotice();

private:
    void leaveTyping(bool byEnter);
    void submit(ImGuiID id, const TextField& field, const std::string& text, const std::string& before);
    void drawOpenTypes(FormState::Rejected& rejected);
    void drawSearch(const Chooser& chooser);
    void needControl(float width) { wantedControl_ = std::max(wantedControl_, width); }

    struct Queued {
        Change change;
        std::string mergeKey;
    };

    AppContext& context_;
    Project& project_;
    CommandStack& stack_;
    FormState& state_;
    bool refit_;
    std::vector<Queued> changes_;

    float gridX_ = 0;
    float cellWidth_ = 0;
    float fieldWidth_ = 0;
    int columns_ = 1;
    int column_ = 0;
    bool stacked_ = false; // labels above the fields
    bool wholeRow_ = false;
    float wantedLabel_ = 0;
    float wantedControl_ = 0;
};

// Case-insensitive, also for the accented letters of German and Hungarian.
bool matchesFilter(const std::string& text, const std::string& filter);
// The translated explanation with the position, counted in characters from 1.
std::string problemText(const UmlTextProblem& problem, const std::string& text);

} // namespace kuml
