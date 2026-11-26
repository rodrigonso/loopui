#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    struct Date
    {
        i16 Year = 0;
        u8 Month = 0;
        u8 Day = 0;

        constexpr bool operator==(const Date& other) const = default;
    };

    enum class Weekday : u8
    {
        Sunday = 0,
        Monday,
        Tuesday,
        Wednesday,
        Thursday,
        Friday,
        Saturday,
    };

    bool IsLeapYear(i32 year);
    u8 DaysInMonth(i32 year, u8 month);
    bool IsValid(Date date);
    Weekday DayOfWeek(Date date);
    i32 Compare(Date a, Date b);
    Date AddDays(Date date, i32 days);
    Date AddMonths(Date date, i32 months);
    Date Today();

    const SChar* MonthName(u8 month);
    const SChar* WeekdayShortName(Weekday day);

    u32 FormatDateIso(Date date, SChar* buffer, u32 capacity);
    u32 FormatDateLong(Date date, SChar* buffer, u32 capacity);
    bool ParseDateIso(const SChar* text, u32 length, Date* outDate);
}

namespace UI::Calendar
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    Date GetCursor(const State* state);
    void SetCursor(State* state, Date date);
    Date GetDisplayedMonth(const State* state);
    void RequestFocus(State* state);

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

        Date _Min = {};
        Date _Max = {};
        Weekday _FirstDayOfWeek = Weekday::Sunday;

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
        Options& FirstDayOfWeek(Weekday d)
        {
            _FirstDayOfWeek = d;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("calendar");
        struct Data
        {
            Date Month = {};
            Date Selected = {};
            Date Min = {};
            Date Max = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Date Selected = {};
        u8 Changed : 1 = false;
    };

    struct DayResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("calendarDay");
        struct Data
        {
            SString Label = {};
            Date Day = {};
            bool Selected = false;
            bool Today = false;
            bool Outside = false;
            TextResult::Data LabelText = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct GridResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("calendarGrid");
        struct Data
        {
            Date Month = {};
            Date Cursor = {};
            bool Keyed = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Result Build(const SChar* id, State* state, Date* selected, const Options& options = {});
    Result Build(const SChar* id, State* state, Date selected, const Options& options = {});
}
