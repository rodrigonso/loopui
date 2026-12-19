#include "loopui/pch_core.h"
#include "loopui/core/time_internal.h"
#include "loopui/core/compiler.h"

#include <atomic>
#include <chrono>
#include <time.h>

namespace
{
    using SteadyClock = std::chrono::steady_clock;

    static_assert(SteadyClock::is_steady, "LoopUI requires a monotonic steady_clock");
    static_assert(SteadyClock::period::num == 1, "steady_clock period must be a unit fraction");
}

u64 Time::GetHighResTicks() { return (u64)SteadyClock::now().time_since_epoch().count(); }

u64 Time::GetHighResTickFrequency() { return (u64)SteadyClock::period::den; }

u64 Time::GetTickCountUs()
{
    return (u64)std::chrono::duration_cast<std::chrono::microseconds>(SteadyClock::now().time_since_epoch()).count();
}

Time::DateTime Time::Internal::GetSystemLocalDateTime()
{
    std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
    time_t seconds = std::chrono::system_clock::to_time_t(now);

    std::chrono::milliseconds sinceEpoch = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
    u16 milliseconds = (u16)(sinceEpoch.count() % 1000);

    struct tm local = {};
#if S_PLATFORM_WINDOWS
    if (localtime_s(&local, &seconds) != 0) return {};
#else
    if (!localtime_r(&seconds, &local)) return {};
#endif

    DateTime result = {};
    result.Year = (u16)(local.tm_year + 1900);
    result.Month = (u16)(local.tm_mon + 1);
    result.Day = (u16)local.tm_mday;
    result.Hour = (u16)local.tm_hour;
    result.Minute = (u16)local.tm_min;
    result.Second = (u16)local.tm_sec;
    result.Milliseconds = milliseconds;
    return result;
}

namespace
{
    constexpr i64 c_noClock = INT64_MIN;
    std::atomic<i64> g_localClockMs = c_noClock;

    constexpr i64 c_msPerDay = 86400000;

    // Days since 1970-01-01 in the proleptic Gregorian calendar (Howard Hinnant's days_from_civil).
    i64 DaysFromCivil(i64 year, u32 month, u32 day)
    {
        year -= month <= 2;
        const i64 era = (year >= 0 ? year : year - 399) / 400;
        const u32 yearOfEra = (u32)(year - era * 400);
        const u32 dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
        const u32 dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
        return era * 146097 + (i64)dayOfEra - 719468;
    }
}

i64 Time::Internal::ToLocalMs(const DateTime& time)
{
    const i64 days = DaysFromCivil(time.Year, time.Month, time.Day);
    return days * c_msPerDay + (((i64)time.Hour * 60 + time.Minute) * 60 + time.Second) * 1000 + time.Milliseconds;
}

Time::DateTime Time::Internal::FromLocalMs(i64 ms)
{
    i64 days = ms / c_msPerDay;
    i64 rest = ms % c_msPerDay;
    if (rest < 0)
    {
        rest += c_msPerDay;
        --days;
    }
    // civil_from_days.
    days += 719468;
    const i64 era = (days >= 0 ? days : days - 146096) / 146097;
    const u32 dayOfEra = (u32)(days - era * 146097);
    const u32 yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const u32 dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const u32 monthIndex = (5 * dayOfYear + 2) / 153;
    DateTime result = {};
    result.Day = (u16)(dayOfYear - (153 * monthIndex + 2) / 5 + 1);
    result.Month = (u16)(monthIndex < 10 ? monthIndex + 3 : monthIndex - 9);
    result.Year = (u16)((i64)yearOfEra + era * 400 + (result.Month <= 2));
    result.Hour = (u16)(rest / 3600000);
    result.Minute = (u16)(rest / 60000 % 60);
    result.Second = (u16)(rest / 1000 % 60);
    result.Milliseconds = (u16)(rest % 1000);
    return result;
}

void Time::Internal::SetLocalClock(i64 localMs) { g_localClockMs.store(localMs, std::memory_order_relaxed); }

void Time::Internal::ClearLocalClock() { g_localClockMs.store(c_noClock, std::memory_order_relaxed); }

Time::DateTime Time::GetLocalDateTime()
{
    const i64 clock = g_localClockMs.load(std::memory_order_relaxed);
    return clock == c_noClock ? Internal::GetSystemLocalDateTime() : Internal::FromLocalMs(clock);
}