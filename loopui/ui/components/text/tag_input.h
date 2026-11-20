#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

// A field that collects short strings as chips: type a tag, then Enter or a comma, and it becomes a
// chip before the caret. Backspace in an empty field removes the last tag; each chip has its own
// remove button, and a focused chip removes itself on Backspace or Delete. Chips wrap onto as many
// lines as they need.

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
        const SChar* _Placeholder = nullptr; // shown while there are no tags and no text
        u8 _AllowDuplicates : 1 = false;

        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
        // By default a tag equal to one already held (ignoring ASCII case) is dropped.
        Options& AllowDuplicates(bool v = true)
        {
            _AllowDuplicates = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("tagInput");
        struct Data
        {
            const SString* Tags = nullptr; // frame copies
            u32 Count = 0;
            f32 FieldFocusT = 0.0f;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Added : 1 = false;   // the user committed at least one tag this frame
        u8 Removed : 1 = false; // the user removed at least one tag this frame
        u8 Changed : 1 = false; // either: the tags differ from last frame's
    };

    struct State;

    // Holds up to maxTags tags of up to maxTagLength UTF-16 code units each, all reserved here
    // up front; longer text is cut to fit when committed.
    State* MakeState(SArena* arena, u32 maxTags = 32, u32 maxTagLength = 64);
    void ReleaseState(State* state); // frees the text field's own reservations; optional

    u32 Count(const State* state);
    u32 Capacity(const State* state);

    // The tag at index, in the order added. Valid until the tags next change.
    SString Get(const State* state, u32 index);

    // Trims surrounding whitespace, then adds the tag unless it is empty, the state is full, or
    // (without allowDuplicates) an equal tag is already held. Returns whether it was added.
    bool Add(State* state, const SChar* text, u32 length, bool allowDuplicates = false);
    void Remove(State* state, u32 index);
    void Clear(State* state); // the tags, not the text being typed

    // The text being typed, not yet a tag: to start the field with a draft, or to empty it.
    void SetText(State* state, const SChar* text, u32 length);

    Result Build(const SChar* id, State* state, const Options& options = {});
}
