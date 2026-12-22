#pragma once
#include "loopui/core/time.h"

namespace Time::Internal
{
    DateTime GetSystemLocalDateTime();

    i64 ToLocalMs(const DateTime& time);
    DateTime FromLocalMs(i64 ms);

    void SetLocalClock(i64 localMs);
    void ClearLocalClock();
}
