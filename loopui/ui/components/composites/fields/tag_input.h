#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/core/types/sstring.h"

namespace UI::TagInput
{
    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Glyph | OptionCap::Face>
    {
        const SChar* _Placeholder = nullptr;
        const SChar* _Delimiters = nullptr;
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;
        u8 _AllowDuplicates : 1 = false;

        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& Delimiters(const SChar* chars)
        {
            _Delimiters = chars;
            return *this;
        }
        Options& Status(ValidationState s)
        {
            _Status = s;
            return *this;
        }
        Options& AllowDuplicates(bool v = true)
        {
            _AllowDuplicates = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("tagInput");
        struct Data
        {
            const SString* Tags = nullptr;
            u32 Count = 0;
            f32 FieldFocusT = 0.0f;
            ValidationState Status = ValidationState::None;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Added : 1 = false;
        u8 Removed : 1 = false;
        u8 Changed : 1 = false;
    };

    struct State;

    State* MakeState(u32 maxTags = 32, u32 maxTagLength = 64);
    void ReleaseState(State* state);

    u32 Count(const State* state);
    u32 Capacity(const State* state);

    // The tag at index, in the order added. Valid until the tags next change.
    SString Get(const State* state, u32 index);

    bool Add(State* state, const SChar* text, u32 length, bool allowDuplicates = false);
    void Remove(State* state, u32 index);
    void Clear(State* state);

    void SetText(State* state, const SChar* text, u32 length);

    using ItemResult = Chip::Result;

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Element& BeginItem(State* state, u32 index);
    ItemResult EndItem(State* state);
    ItemResult BuildItem(State* state, u32 index);
    Result End(State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});
}
