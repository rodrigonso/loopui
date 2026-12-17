#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/core/types/sstring.h"

namespace UI::TimePicker
{
    struct TimeOfDay
    {
        u8 Hour = 0;
        u8 Minute = 0;

        constexpr bool operator==(const TimeOfDay& other) const = default;
    };

    inline constexpr TimeOfDay NoTime = { 0xFF, 0xFF };

    bool IsValid(TimeOfDay time);
    TimeOfDay Now();

    u32 FormatTime24(TimeOfDay time, SChar* buffer, u32 capacity);
    u32 FormatTime12(TimeOfDay time, SChar* buffer, u32 capacity);

    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        SString _Placeholder = {};
        u8 _MinuteStep = 1;
        u8 _Use12Hour : 1 = false;
        u8 _Required : 1 = false;
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;

        Options& Placeholder(SString p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& Required(bool v = true)
        {
            _Required = v;
            return *this;
        }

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
        Options& Anchor(Overlay::Anchor a)
        {
            _Anchor = a;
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
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("timePicker");
        struct Data
        {
            TimeOfDay Value = {};
            bool Expanded = false;
            ValidationState Status = ValidationState::None;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        TimeOfDay Value = {};
        u8 Changed : 1 = false;
        u8 Committed : 1 = false;
        u8 Open : 1 = false;
    };

    struct ColumnResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("timePickerColumn");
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
