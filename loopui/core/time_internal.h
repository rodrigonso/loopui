#pragma once
#include "loopui/core/time.h"

namespace Time::Internal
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
