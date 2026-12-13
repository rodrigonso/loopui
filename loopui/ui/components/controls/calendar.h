#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/core/types/sstring.h"

namespace UI::Calendar
{
    struct Date
    {
        i16 Year = 0;
        u8 Month = 0;
        u8 Day = 0;

        constexpr bool operator==(const Date& other) const = default;
    };

    struct DateRange
    {
        Date Start = {};
        Date End = {};

        constexpr bool operator==(const DateRange& other) const = default;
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
    bool IsComplete(DateRange range);
    DateRange Normalize(DateRange range);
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

    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    Date Cursor(const State* state);
    void SetCursor(State* state, Date date);
    Date DisplayedMonth(const State* state);
    void RequestFocus(State* state);

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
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
            Date SelectedEnd = {};
            Date Min = {};
            Date Max = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Date Selected = {};
        u8 Changed : 1 = false;
        u8 Cancelled : 1 = false;
    };

    struct RangeResult : ElementResult
    {
        DateRange Range = {};
        u8 Changed : 1 = false;
        u8 Complete : 1 = false;
        u8 Cancelled : 1 = false;
    };

    struct DayResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("calendarDay");
        struct Data
        {
            SString Label = {};
            Date Day = {};
            bool Selected = false;
            bool InRange = false;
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
    RangeResult BuildRange(const SChar* id, State* state, DateRange* selected, const Options& options = {});
    RangeResult BuildRange(const SChar* id, State* state, DateRange selected, const Options& options = {});
}
