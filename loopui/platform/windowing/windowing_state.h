#pragma once
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/windowing/windowing_internal.h"

namespace Windowing::Internal
{
    bool BackdropsAllowed();

    struct WindowState
    {
        LaunchConfig Launch = {};
        SLock MetricsLock = {};
        FrameMetrics Metrics = {};
        u32 PresentedGeneration = 0;
        u32 WaitingGeneration = 0;
        bool WaitingForResize = false;
        bool RenderThreadActive = false;

        FrameMetrics ReadMetrics()
        {
            SLockAcquire(&MetricsLock);
            const FrameMetrics snapshot = Metrics;
            SLockRelease(&MetricsLock);
            return snapshot;
        }

        bool MarkPresented(u32 generation)
        {
            SLockAcquire(&MetricsLock);
            if ((i32)(generation - PresentedGeneration) > 0) PresentedGeneration = generation;
            const bool ready = WaitingForResize && (i32)(PresentedGeneration - WaitingGeneration) >= 0;
            if (ready) WaitingForResize = false;
            SLockRelease(&MetricsLock);
            return ready;
        }

        // Only the window thread writes metrics. Never hold the lock across native calls.
        void UpdateBackdrop(Backdrop requested, bool allowed, auto apply, bool restore = false)
        {
            BackdropState next = { requested, allowed ? requested : Backdrop::Solid };
            if (restore || next.Effective != Metrics.Backdrop.Effective)
            {
                if (next.Effective != Backdrop::Solid && !apply(next.Effective)) next.Effective = Backdrop::Solid;
                if (next.Effective == Backdrop::Solid) apply(Backdrop::Solid);
            }
            if (next == Metrics.Backdrop) return;
            SLockAcquire(&MetricsLock);
            Metrics.Backdrop = next;
            SLockRelease(&MetricsLock);
            EventQueue::Wake(Launch.Events);
        }
    };
}
