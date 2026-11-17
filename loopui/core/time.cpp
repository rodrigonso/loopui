#include "loopui/pch.h"
#include "loopui/core/time.h"
#include "loopui/core/compiler.h"

#include <chrono>
#include <time.h>

// steady_clock is the monotonic clock on every target: QueryPerformanceCounter on Windows,
// mach_absolute_time on Darwin. Reporting its native period as the "tick frequency" keeps
// ticks and frequency consistent, which is all callers need — every one of them divides a
// tick difference by the frequency rather than assuming a particular unit.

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

Time::DateTime Time::GetLocalDateTime()
{
    // Wall-clock time needs system_clock, not steady_clock: only the former is tied to the
    // civil calendar. C++20's zoned_time would express this natively, but it depends on a
    // time-zone database that is not reliably present across the STLs LoopUI targets, so
    // this uses the C library conversion instead.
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
