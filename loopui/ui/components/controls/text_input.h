#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::TextInput
{
    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Glyph | OptionCap::Face>
    {
        const SChar* _Placeholder = nullptr;
        const SChar* _Prefix = nullptr;
        const SChar* _Suffix = nullptr;
        TextHighlightCallback _Highlights = nullptr;
        void* _HighlightsUserData = nullptr;
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;
        Icons::Icon _LeadingIcon = {};
        Icons::Icon _TrailingIcon = {};

        Icons::Icon _LeadingButton = {};
        Icons::Icon _TrailingButton = {};
        u8 _TrailingButtonDivider : 1 = false;
        u8 _Clearable : 1 = false;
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
        Options& Prefix(const SChar* p)
        {
            _Prefix = p;
            return *this;
        }
        Options& Suffix(const SChar* s)
        {
            _Suffix = s;
            return *this;
        }
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        Options& Status(ValidationState s)
        {
            _Status = s;
            return *this;
        }
        Options& Clearable(bool v = true)
        {
            _Clearable = v;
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
        Options& Highlights(TextHighlightCallback fn, void* userData = nullptr)
        {
            _Highlights = fn;
            _HighlightsUserData = userData;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("textInput");
        struct Data;
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u16 SubmitModifiers = 0;
        u8 Changed : 1 = false;
        u8 Cleared : 1 = false;
        u8 LeadingButtonClicked : 1 = false;
        u8 TrailingButtonClicked : 1 = false;
        u8 BackspaceAtStart : 1 = false;
        u8 Submitted : 1 = false;
        u8 Cancelled : 1 = false;
    };

    f32 ComputeHeightNoBorder(ComponentSize size, bool hasButtonAffordance);

    struct State;

    State* MakeState(u32 initialCapacity = 256);
    void ReleaseState(State* state);

    // The returned string aliases the live buffer: it is valid until the next edit, and never
    // across frames. Copy it if it has to outlive the call.
    SString Text(State* state);
    u64 Revision(const State* state);
    void SetText(State* state, const SChar* text, u32 length);
    void Clear(State* state);

    void RequestFocus(State* state, bool selectAll = true);
    bool IsFocused(const State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Element& BeginLeading(State* state);
    void EndLeading(State* state);
    Element& BeginTrailing(State* state);
    void EndTrailing(State* state);
    Result End(State* state);
}
