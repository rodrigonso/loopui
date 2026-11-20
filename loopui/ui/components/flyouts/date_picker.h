#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/calendar.h"
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/core/types/sstring.h"

namespace UI::DatePicker
{
    enum class Format : u8
    {
        Iso = 0, // 2024-05-17
        Long,    // May 17, 2024
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the picker's own reservations; optional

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
        Date _Min = {}; // no date: unbounded
        Date _Max = {};
        DatePicker::Format _Format = DatePicker::Format::Iso;
        Weekday _FirstDayOfWeek = Weekday::Sunday;
        FlyoutCore::Anchor _Anchor = FlyoutCore::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;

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
        // No fill or edge until the pointer reaches it, for a picker set into a toolbar.
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
    };

    // The field. The flyout under it is a FlyoutCore panel with id "<id>_flyout" holding a
    // Calendar with id "<id>_calendar".
    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("datePicker");
        struct Data
        {
            Date Value = {};
            bool Expanded = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Date Value = {};
        u8 Changed : 1 = false;
        u8 Open : 1 = false;
    };

    // The pointer form writes a newly picked date back through value.
    Result Build(const SChar* id, State* state, Date* value, const Options& options = {});
    Result Build(const SChar* id, State* state, Date value, const Options& options = {});
}
