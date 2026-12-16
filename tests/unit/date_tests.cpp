#include "tests/unit/support.h"
#include "loopui/ui/components/controls/calendar.h"

namespace UnitTests
{
    void Calendar_LeapYearsAndMonthLengths_ValidateDatesAndWeekdays()
    {
        Expect(UI::Calendar::IsLeapYear(2000) && UI::Calendar::IsLeapYear(2024) && UI::Calendar::IsLeapYear(1600), "leap years");
        Expect(!UI::Calendar::IsLeapYear(1900) && !UI::Calendar::IsLeapYear(2023) && !UI::Calendar::IsLeapYear(2100), "non-leap years");
        Expect(UI::Calendar::DaysInMonth(2024, 2) == 29 && UI::Calendar::DaysInMonth(2023, 2) == 28 && UI::Calendar::DaysInMonth(2024, 4) == 30, "days in month");
        Expect(UI::Calendar::DaysInMonth(2024, 12) == 31 && UI::Calendar::DaysInMonth(2024, 13) == 0, "December and out-of-range month");
        Expect(UI::Calendar::IsValid({ 2024, 2, 29 }) && !UI::Calendar::IsValid({ 2023, 2, 29 }) && !UI::Calendar::IsValid({ 2024, 0, 1 }), "date validity");
        Expect(UI::Calendar::DayOfWeek({ 2024, 5, 17 }) == UI::Calendar::Weekday::Friday, "2024-05-17 is Friday");
        Expect(UI::Calendar::DayOfWeek({ 2000, 1, 1 }) == UI::Calendar::Weekday::Saturday, "2000-01-01 is Saturday");
        Expect(UI::Calendar::DayOfWeek({ 1970, 1, 1 }) == UI::Calendar::Weekday::Thursday, "1970-01-01 is Thursday");
        Expect(UI::Calendar::DayOfWeek({ 1582, 10, 15 }) == UI::Calendar::Weekday::Friday, "1582-10-15 is Friday");
    }

    void Calendar_DayAndMonthOffsets_ClampAcrossYearBoundaries()
    {
        Expect((UI::Calendar::AddMonths({ 2024, 1, 31 }, 1) == UI::Calendar::Date{ 2024, 2, 29 }), "AddMonths clamps to leap Feb");
        Expect((UI::Calendar::AddMonths({ 2023, 1, 31 }, 1) == UI::Calendar::Date{ 2023, 2, 28 }), "AddMonths clamps to common Feb");
        Expect((UI::Calendar::AddMonths({ 2024, 11, 30 }, 3) == UI::Calendar::Date{ 2025, 2, 28 }), "AddMonths crosses year");
        Expect((UI::Calendar::AddMonths({ 2024, 3, 15 }, -14) == UI::Calendar::Date{ 2023, 1, 15 }), "AddMonths negative");
        Expect((UI::Calendar::AddDays({ 2023, 12, 31 }, 1) == UI::Calendar::Date{ 2024, 1, 1 }), "AddDays next year");
        Expect((UI::Calendar::AddDays({ 2024, 3, 1 }, -1) == UI::Calendar::Date{ 2024, 2, 29 }), "AddDays leap day back");
        Expect((UI::Calendar::AddDays({ 2024, 1, 1 }, 366) == UI::Calendar::Date{ 2025, 1, 1 }), "AddDays leap year");
        Expect(UI::Calendar::Compare({ 2024, 5, 17 }, { 2024, 6, 1 }) < 0 && UI::Calendar::Compare({ 2024, 5, 17 }, { 2024, 5, 17 }) == 0, "date compare");
    }

    void Calendar_DateStrings_RoundTripValidIsoDates()
    {
        SChar text[32];
        UI::Calendar::FormatDateIso({ 2024, 5, 7 }, text, 32);
        Expect(SStr_Compare(text, S("2024-05-07")) == 0, "FormatDateIso");
        UI::Calendar::FormatDateLong({ 2024, 5, 7 }, text, 32);
        Expect(SStr_Compare(text, S("May 7, 2024")) == 0, "FormatDateLong");
        UI::Calendar::Date parsed = {};
        Expect((UI::Calendar::ParseDateIso(S("2024-02-29"), 10, &parsed) && parsed == UI::Calendar::Date{ 2024, 2, 29 }), "ParseDateIso leap day");
        Expect(!UI::Calendar::ParseDateIso(S("2023-02-29"), 10, &parsed) && !UI::Calendar::ParseDateIso(S("2024-5-17"), 9, &parsed), "ParseDateIso rejects invalid");
    }
}
