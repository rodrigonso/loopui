#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/calendar.h"
#include "loopui/ui/components/flyouts/flyout_core.h"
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

        SString _Placeholder = {};
        Date _Min = {};
        Date _Max = {};
        DatePicker::Format _Format = DatePicker::Format::Iso;
        Weekday _FirstDayOfWeek = Weekday::Sunday;
        FlyoutCore::Anchor _Anchor = FlyoutCore::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;
        u8 _Required : 1 = false;

        Options& Placeholder(SString p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& Min(Date d)
        {
            _Min = d;
            return *this;
        }
        Options& Max(Date d)
        {
            _Max = d;
            return *this;
        }
        Options& Format(DatePicker::Format f)
        {
            _Format = f;
            return *this;
        }
        Options& FirstDayOfWeek(Weekday d)
        {
            _FirstDayOfWeek = d;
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
            Date Value = {};
            bool Expanded = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Date Value = {};
        u8 Changed : 1 = false;
        u8 Committed : 1 = false;
        u8 Open : 1 = false;
    };

    Result Build(const SChar* id, State* state, Date* value, const Options& options = {});
    Result Build(const SChar* id, State* state, Date value, const Options& options = {});
}
