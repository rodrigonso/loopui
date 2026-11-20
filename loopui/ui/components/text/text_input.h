#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text_core.h"
#include "loopui/core/types/sstring.h"

// A single- or few-line editable field.
//
// The field lays out as a row: an optional leading icon, the text area, then an optional trailing
// icon. Callers using BeginBuild/EndBuild may emit their own elements before EndBuild; those land
// after the trailing icon, at the outer edge of the row.

namespace UI::TextInput
{
    struct Options : ElementOptions
    {
        S_UI_NO_PARAGRAPH_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_GLYPH_BUILDERS(Options)
        S_UI_FACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        const SChar* _Placeholder = nullptr;
        FieldStyle _Style = FieldStyle::Outlined;
        Icons::Icon _LeadingIcon = {};
        Icons::Icon _TrailingIcon = {};

        Icons::Icon _LeadingButton = {};
        Icons::Icon _TrailingButton = {};
        u8 _TrailingButtonDivider : 1 = false;
        u16 _MinLines = 1;
        u16 _MaxLines = 0; // 0 = grow without limit; beyond it the field scrolls

        // In UTF-16 code units. 0, the default, means unlimited. Bounds insertions only — it does
        // not truncate text already in the buffer, so seed the field through SetText with a value
        // that already fits.
        u32 _MaxLength = 0;
        u8 _AutoFocus : 1 = false;
        u8 _Multiline : 1 = false; // Enter inserts a newline; Ctrl/Cmd+Enter still submits
        u8 _WrapText : 1 = true;   // multiline only; unwrapped lines scroll horizontally
        u8 _ReadOnly : 1 = false;  // still focusable, selectable and copyable; edits are refused
        u8 _Password : 1 = false;
        u8 _Revealable : 1 = false;

        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
        // No fill or edge, for a field set into a surface that already frames it.
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        Options& LeadingIcon(Icons::Icon i)
        {
            _LeadingIcon = i;
            return *this;
        }
        Options& TrailingIcon(Icons::Icon i)
        {
            _TrailingIcon = i;
            return *this;
        }
        Options& LeadingButton(Icons::Icon i)
        {
            _LeadingButton = i;
            return *this;
        }
        Options& TrailingButton(Icons::Icon i)
        {
            _TrailingButton = i;
            return *this;
        }
        Options& TrailingButtonDivider(bool v = true)
        {
            _TrailingButtonDivider = v;
            return *this;
        }
        Options& AutoFocus(bool v = true)
        {
            _AutoFocus = v;
            return *this;
        }
        Options& Multiline(bool v = true)
        {
            _Multiline = v;
            return *this;
        }
        Options& WrapText(bool v = true)
        {
            _WrapText = v;
            return *this;
        }
        Options& ReadOnly(bool v = true)
        {
            _ReadOnly = v;
            return *this;
        }
        Options& MinLines(u16 v)
        {
            _MinLines = v;
            return *this;
        }
        Options& MaxLines(u16 v)
        {
            _MaxLines = v;
            return *this;
        }
        Options& MaxLength(u32 v)
        {
            _MaxLength = v;
            return *this;
        }
        // Draws a bullet per UTF-16 code unit and refuses copy and cut; paste still works. Word
        // motion and double-click span the whole text. Always a single line. While the text is
        // hidden, snapshots report the bullets as the value, never the text.
        Options& Password(bool v = true)
        {
            _Password = v;
            return *this;
        }
        // With Password: a trailing button that shows the text while toggled on. It takes the
        // trailing button slot, so it is ignored when a TrailingButton is also set.
        Options& Revealable(bool v = true)
        {
            _Revealable = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("textInput");
        struct Data
        {
            // Read when the frame is captured rather than copied every frame.
            const TextCore::State* Content = nullptr;
            TextCore::Frame Frame = {};
            TextCore::Palette Palette = {};
            ElementID EditorIdentity = {};
            bool ReadOnly = false;
            bool Password = false;
            bool Masked = false; // Content holds the bullets drawn in place of a password
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Changed : 1 = false;
        u8 LeadingButtonClicked : 1 = false;
        u8 TrailingButtonClicked : 1 = false;
    };

    f32 ComputeHeightNoBorder(ComponentSize size, bool hasButtonAffordance);

    struct State;

    // The arena must live as long as the state: a password field adds its mask to it on first use.
    // It must also outlive every frame that builds the field, until the next frame begins.
    State* MakeState(SArena* arena, u32 initialCapacity = 256);
    void ReleaseState(State* state); // frees the field's own reservations; optional

    // The returned string aliases the live buffer: it is valid until the next edit, and never
    // across frames. Copy it if it has to outlive the call.
    SString GetText(State* state);
    void SetText(State* state, const SChar* text, u32 length);
    void Clear(State* state);

    void RequestFocus(State* state, bool selectAll = true);
    bool IsFocused(const State* state);

    // The whole field in one call. Use BeginBuild/EndBuild instead only to emit elements into the
    // field's own row.
    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    Result EndBuild(State* state);
}
