#pragma once
#include <stdint.h>

#include "loopui/core/time.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/runtime/context.h"

namespace Runtime::HostLoop
{
    inline u64 Now() { return Time::GetTickCountUs(); }

    inline bool WaitForFrame(SEvent* wake, const FrameOutput& last)
    {
        if (last.Reasons) return false;
        if (!last.WakeAtUs)
        {
            SEventWait(wake);
            return true;
        }

        const u64 now = Now();
        if (last.WakeAtUs <= now) return false;
        const u64 remainingUs = last.WakeAtUs - now;
        const u64 timeoutMs = remainingUs / 1000 + (remainingUs % 1000 != 0 ? 1 : 0);
        SEventWaitFor(wake, timeoutMs > UINT32_MAX ? UINT32_MAX : (u32)timeoutMs);
        return true;
    }
}
