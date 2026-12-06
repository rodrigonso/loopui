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
}
