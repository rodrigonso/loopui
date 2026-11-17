#pragma once
#include "loopui/core/types/basictypes.h"

// Portable — no backend. The monotonic clocks come from std::chrono::steady_clock.

namespace Time
{
    // Monotonic, arbitrary origin. Divide differences by the frequency to get seconds; a tick
    // is never an absolute time.
    u64 GetHighResTicks();
    u64 GetHighResTickFrequency();

    // Real monotonic clock in whole microseconds.
    u64 GetTickCountUs();

    struct DateTime
    {
        u16 Year, Month, Day, Hour, Minute, Second, Milliseconds;
    };

    // Local wall clock. Can jump backwards when the clock is adjusted, so never measure a
    // duration with it.
    DateTime GetLocalDateTime();
}
