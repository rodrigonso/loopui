#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/core/types/sstring.h"

namespace UI::DatePicker
{
    enum class Format : u8
    {
        Iso = 0,
        Long,
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        SString _Placeholder = {};
        Calendar::Date _Min = {};
        Calendar::Date _Max = {};
        DatePicker::Format _Format = DatePicker::Format::Iso;
        Calendar::Weekday _FirstDayOfWeek = Calendar::Weekday::Sunday;
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;
        u8 _Required : 1 = false;

        Options& Placeholder(SString p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& Min(Calendar::Date d)
        {
            _Min = d;
            return *this;
        }
        Options& Max(Calendar::Date d)
        {
            _Max = d;
            return *this;
        }
        Options& Format(DatePicker::Format f)
        {
            _Format = f;
            return *this;
        }
        Options& FirstDayOfWeek(Calendar::Weekday d)
        {
            _FirstDayOfWeek = d;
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
        Options& Required(bool v = true)
        {
            _Required = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("datePicker");
        struct Data
        {
            Calendar::Date Value = {};
            bool Expanded = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Calendar::Date Value = {};
        u8 Changed : 1 = false;
        u8 Committed : 1 = false;
        u8 Open : 1 = false;
    };

    Result Build(const SChar* id, State* state, Calendar::Date* value, const Options& options = {});
    Result Build(const SChar* id, State* state, Calendar::Date value, const Options& options = {});
}
