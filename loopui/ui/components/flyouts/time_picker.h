#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    // A wall-clock time to the minute. The value-initialised time is midnight.
    struct TimeOfDay
    {
        u8 Hour = 0;   // 0-23
        u8 Minute = 0; // 0-59

        constexpr bool operator==(const TimeOfDay& other) const = default;
    };

    bool IsValid(TimeOfDay time);

    // Both write a terminated string and return its length, or 0 for an invalid time.
    u32 FormatTime24(TimeOfDay time, SChar* buffer, u32 capacity); // "14:30"
    u32 FormatTime12(TimeOfDay time, SChar* buffer, u32 capacity); // "2:30 PM"
}

namespace UI::TimePicker
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the picker's own reservations; optional

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state); // discards the time being picked

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        u8 _MinuteStep = 1; // 1, 5, 15 or any other divisor of 60
        u8 _Use12Hour : 1 = false;
        FlyoutCore::Anchor _Anchor = FlyoutCore::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;

        Options& MinuteStep(u8 step)
        {
            _MinuteStep = step;
            return *this;
        }
        Options& Use12Hour(bool v = true)
        {
            _Use12Hour = v;
            return *this;
        }
        Options& Anchor(FlyoutCore::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
        // No fill or edge until the pointer reaches it, for a picker set into a toolbar.
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
    };

    // The field. Its flyout, "<id>_flyout", holds the hour, minute and, on a 12-hour clock,
    // AM/PM columns, then cancel and accept buttons, "__cancel" and "__ok". A pick only becomes
    // the value on accept or Enter.
    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("timePicker");
        struct Data
        {
            TimeOfDay Value = {};
            bool Expanded = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        TimeOfDay Value = {};
        u8 Changed : 1 = false;
        u8 Open : 1 = false;
    };

    // One column of the flyout: a focus stop whose up and down arrows step its value.
    struct ColumnResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("timePickerColumn");
        struct Data
        {
            SString Value = {}; // the label of the picked row: "14", "05", "PM"
            bool Keyed = false; // the arrow keys have moved a value since the flyout opened
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // The pointer form writes a committed time back through value.
    Result Build(const SChar* id, State* state, TimeOfDay* value, const Options& options = {});
    Result Build(const SChar* id, State* state, TimeOfDay value, const Options& options = {});
}
