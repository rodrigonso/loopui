#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::TagInput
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
        u8 _AllowDuplicates : 1 = false;

        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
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
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Added : 1 = false;
        u8 Removed : 1 = false;
        u8 Changed : 1 = false;
    };

    struct State;

    State* MakeState(SArena* arena, u32 maxTags = 32, u32 maxTagLength = 64);
    void ReleaseState(State* state);

    u32 Count(const State* state);
    u32 Capacity(const State* state);

    // The tag at index, in the order added. Valid until the tags next change.
    SString Get(const State* state, u32 index);

    bool Add(State* state, const SChar* text, u32 length, bool allowDuplicates = false);
    void Remove(State* state, u32 index);
    void Clear(State* state);

    void SetText(State* state, const SChar* text, u32 length);

    Result Build(const SChar* id, State* state, const Options& options = {});
}
