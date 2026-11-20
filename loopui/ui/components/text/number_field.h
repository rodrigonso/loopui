#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/text/text_input.h"

// A numeric field: a TextInput whose text is committed as a number, with decrement and increment
// buttons at its trailing edge.
//
// Typed text is committed on Enter, on losing focus, or before a step; it is rounded to the
// field's decimals and clamped to its bounds, and text that is not a number reverts to the
// previous value. The caller owns the value, like Slider: pass it in, store Result::Value when
// Changed.

namespace UI::NumberField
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
        // Unset bounds are ±1e15, the range a double holds to the unit with decimals to spare.
        Opt<f64> _Min = {};
        Opt<f64> _Max = {};
        f64 _Step = 1.0;
        f64 _PageStep = 0.0; // 0 takes ten steps
        const SChar* _Placeholder = nullptr;
        // Digits after the point. A step finer than this widens it, so stepping never rounds away.
        u8 _Decimals = 0;

        Options& Min(f64 v)
        {
            _Min = v;
            return *this;
        }
        Options& Max(f64 v)
        {
            _Max = v;
            return *this;
        }
        Options& Range(f64 min, f64 max)
        {
            _Min = min;
            _Max = max;
            return *this;
        }
        Options& Step(f64 v)
        {
            _Step = v;
            return *this;
        }
        Options& PageStep(f64 v)
        {
            _PageStep = v;
            return *this;
        }
        Options& Decimals(u8 v)
        {
            _Decimals = v;
            return *this;
        }
        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("numberField");
        struct Data
        {
            f64 Value = 0.0;
            f64 Min = 0.0;
            f64 Max = 0.0;
            f64 Step = 1.0;
            u8 Decimals = 0;
            u8 HasMin : 1 = false;
            u8 HasMax : 1 = false;
            u8 Editing : 1 = false; // the text holds an edit not yet committed
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        f64 Value = 0.0;
        u8 Changed : 1 = false;
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the field's own reservations; optional

    bool IsFocused(const State* state);

    Result Build(const SChar* id, State* state, f64 value, const Options& options = {});

    // The scoped pair: what the caller builds in between goes inside the field, after the text and
    // before the buttons, such as a unit.
    Element& BeginBuild(const SChar* id, State* state, f64 value, const Options& options = {});
    Result EndBuild(State* state);
}