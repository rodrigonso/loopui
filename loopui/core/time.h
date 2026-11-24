#pragma once
#include "loopui/core/types/basictypes.h"

namespace Time
{
    u64 GetHighResTicks();
    u64 GetHighResTickFrequency();

    u64 GetTickCountUs();

    struct DateTime
    {
        u16 Year, Month, Day, Hour, Minute, Second, Milliseconds;
    };

    // The local date and time the app sees. Under the harness, its virtual clock.
    DateTime GetLocalDateTime();

    namespace Internal
    {
        // The system's local time, whatever the app's clock says: for logs.
        DateTime GetSystemLocalDateTime();

        // Local time as milliseconds since 1970-01-01T00:00 local, with no time zone: every day has
        // 24 hours. Reads Year to Milliseconds; Year 1970 to 9999.
        i64 ToLocalMs(const DateTime& time);
        DateTime FromLocalMs(i64 ms);

        // Makes GetLocalDateTime return this time, on every thread, until cleared.
        void SetLocalClock(i64 localMs);
        void ClearLocalClock();
    }
}
