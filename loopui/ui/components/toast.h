#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

// Transient notifications stacked in a corner of the window. Show() queues one from anywhere;
// Build() draws the stack once per frame, after everything it should float over.
namespace UI::Toast
{
    enum class Kind : u8
    {
        Info = 0,
        Success,
        Warning,
        Danger
    };

    enum class Corner : u8
    {
        BottomRight = 0,
        BottomLeft,
        TopRight,
        TopLeft
    };

    // Names one shown toast. Zero is never a valid handle.
    using Handle = u32;

    inline constexpr u32 c_defaultDurationMs = 4000;

    // The text is copied into the state, so frame strings are fine here. Longer text than the
    // state keeps (127 characters of title, 511 of message, 47 of action label) is cut off.
    struct Params
    {
        SString Title = {};
        SString Message = {};
        Toast::Kind Kind = Toast::Kind::Info;
        // How long it shows before dismissing itself, paused while hovered or focused. Zero keeps
        // it until it is closed.
        u32 DurationMs = c_defaultDurationMs;
        // Adds a button that reports the toast through Result::ActionToast, then dismisses it.
        SString ActionLabel = {};
    };

    // Styles each toast card; Width and MaxWidth size it.
    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_NO_INTERACTION_BUILDERS
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        Toast::Corner _Corner = Toast::Corner::BottomRight;

        Options& Corner(Toast::Corner corner)
        {
            _Corner = corner;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("toastHost");
        struct Data
        {
            u32 Count = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        // The toast whose action button was clicked this frame, or zero.
        Handle ActionToast = 0;
    };

    // One toast card in the stack, for the harness.
    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("toast");
        struct Data
        {
            SString Title = {};
            SString Message = {};
            SString Action = {};
            Toast::Kind Kind = Toast::Kind::Info;
            Toast::Handle Handle = 0;
            bool Sticky = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct State;

    // `capacity` is how many toasts show at once; showing one more dismisses the oldest. Their text
    // is kept in `arena` as they are shown, so it must live as long as the state.
    State* MakeState(SArena* arena, u32 capacity = 6);
    void ReleaseState(State* state);

    Handle Show(State* state, const Params& params);
    // Starts the toast's exit. Unknown or already dismissed handles are ignored.
    void Dismiss(State* state, Handle handle);
    void Clear(State* state);
    // Toasts on screen, not counting any that are leaving.
    u32 Count(const State* state);

    // Builds the stack in the Modal layer. Call it once per frame, after the page and any sheets
    // or popovers it should sit above.
    Result Build(const SChar* id, State* state, const Options& options = {});
}