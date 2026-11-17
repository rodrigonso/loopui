#pragma once
#include <stdint.h>

#include "loopui/core/time.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/runtime/context.h"

// The wait shared by hosts that run on the system clock.
namespace Runtime::HostLoop
{
    inline u64 Now() { return Time::GetTickCountUs(); }

    // Sleeps until the next frame is due: at once when the last frame asked for another,
    // otherwise until something is posted to the context's queue or its scheduled time
    // arrives. Returns whether it slept; a frame after an idle wait advances no animation.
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
