#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text_core.h"
#include "loopui/core/types/sstring.h"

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
        u16 _MaxLines = 0;

        u32 _MaxLength = 0;
        u8 _AutoFocus : 1 = false;
        u8 _Multiline : 1 = false;
        u8 _WrapText : 1 = true;
        u8 _ReadOnly : 1 = false;
        u8 _Password : 1 = false;
        u8 _Revealable : 1 = false;

        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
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
        Options& Password(bool v = true)
        {
            _Password = v;
            return *this;
        }
        Options& Revealable(bool v = true)
        {
            _Revealable = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("textInput");
        struct Data
        {
            const TextCore::State* Content = nullptr;
            TextCore::Frame Frame = {};
            TextCore::Palette Palette = {};
            ElementID EditorIdentity = {};
            bool ReadOnly = false;
            bool Password = false;
            bool Masked = false;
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
    void ReleaseState(State* state);

    // The returned string aliases the live buffer: it is valid until the next edit, and never
    // across frames. Copy it if it has to outlive the call.
    SString GetText(State* state);
    void SetText(State* state, const SChar* text, u32 length);
    void Clear(State* state);

    void RequestFocus(State* state, bool selectAll = true);
    bool IsFocused(const State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    Result EndBuild(State* state);
}
