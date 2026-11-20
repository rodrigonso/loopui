#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    // A day in the proleptic Gregorian calendar. Month zero is no date at all, which is what a
    // value-initialised Date holds.
    struct Date
    {
        i16 Year = 0;
        u8 Month = 0; // 1-12
        u8 Day = 0;   // 1-31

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
    u8 DaysInMonth(i32 year, u8 month); // 0 for a month outside 1-12
    bool IsValid(Date date);
    Weekday DayOfWeek(Date date);
    i32 Compare(Date a, Date b); // negative, zero or positive, like a string compare
    Date AddDays(Date date, i32 days);
    // Lands on the same day of the target month, or that month's last day when it is shorter:
    // January 31 plus one month is February 28 or 29.
    Date AddMonths(Date date, i32 months);
    Date Today(); // the local wall-clock date

    const SChar* MonthName(u8 month);          // "January"; empty outside 1-12
    const SChar* WeekdayShortName(Weekday day); // "Mo"

    // Both write a terminated string and return its length, or 0 for an invalid date.
    u32 FormatDateIso(Date date, SChar* buffer, u32 capacity);  // "2024-05-17"
    u32 FormatDateLong(Date date, SChar* buffer, u32 capacity); // "May 17, 2024"
    // Accepts exactly YYYY-MM-DD naming a valid date.
    bool ParseDateIso(const SChar* text, u32 length, Date* outDate);
}

namespace UI::Calendar
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // nothing to free; for symmetry

    // The keyboard cursor, the day Enter selects. Setting it shows its month.
    Date GetCursor(const State* state);
    void SetCursor(State* state, Date date);
    // The first day of the month on show.
    Date GetDisplayedMonth(const State* state);
    // Gives the day grid keyboard focus on the next build, for a calendar that has just opened.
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

        Date _Min = {}; // no date: unbounded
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
        static constexpr const SChar* TypeName = S("calendar");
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

    // One day button in the grid. Its name is the day number.
    struct DayResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("calendarDay");
        struct Data
        {
            SString Label = {};
            Date Day = {};
            bool Selected = false;
            bool Today = false;
            bool Outside = false; // a day of the month before or after the one on show
            // The day number, which the cell measures and draws itself rather than through a Text child.
            TextResult::Data LabelText = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // The 6x7 day grid: one focus stop that the arrow keys move a cursor around.
    struct GridResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("calendarGrid");
        struct Data
        {
            Date Month = {};
            Date Cursor = {};
            bool Keyed = false; // the arrow keys moved the cursor since the grid took focus
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // The pointer form writes a newly selected day back through selected.
    Result Build(const SChar* id, State* state, Date* selected, const Options& options = {});
    Result Build(const SChar* id, State* state, Date selected, const Options& options = {});
}
