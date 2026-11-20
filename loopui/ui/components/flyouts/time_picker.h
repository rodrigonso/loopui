#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    struct TimeOfDay
    {
        u8 Hour = 0;
        u8 Minute = 0;

        constexpr bool operator==(const TimeOfDay& other) const = default;
    };

    bool IsValid(TimeOfDay time);

    u32 FormatTime24(TimeOfDay time, SChar* buffer, u32 capacity);
    u32 FormatTime12(TimeOfDay time, SChar* buffer, u32 capacity);
}

namespace UI::TimePicker
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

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

        u8 _MinuteStep = 1;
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
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
    };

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

    struct ColumnResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("timePickerColumn");
        struct Data
        {
            SString Value = {};
            bool Keyed = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Result Build(const SChar* id, State* state, TimeOfDay* value, const Options& options = {});
    Result Build(const SChar* id, State* state, TimeOfDay value, const Options& options = {});
}
