#include "loopui/pch_platform.h"
#include "loopui/platform/tasks/tasks_internal.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/runtime/event_queue.h"

// Delayed and periodic tasks on a queue with virtual time wait here, on its clock, instead of
// on the platform's timers. Advance hands each due one to the backend as a plain task; its work
// and completion run as any task's would, and a periodic one waits again after its completion.
namespace Tasks
{
    namespace
    {
        constexpr u32 c_maxTimers = 64;
        constexpr u32 c_timerBit = 0x40000000;

        enum class TimerState : u8
        {
            Free,
            Waiting,
            Running,
            Completing,
            Canceled,
        };

        struct Timer
        {
            Fn Work = nullptr;
            CompletionFn Done = nullptr;
            void* Context = nullptr;
            Runtime::EventQueue::Queue* Completions = nullptr;
            u64 DueUs = 0;
            u32 PeriodMs = 0;
            u32 Generation = 0;
            TimerState State = TimerState::Free;
            bool CanceledItself = false;
            Handle Task = InvalidHandle;
        };

        SLock g_lock = {};
        Timer g_timers[c_maxTimers] = {};
        thread_local u32 tls_runningTimer = UINT32_MAX;

        bool IsTimer(Handle h) { return h.Index != UINT32_MAX && (h.Index & c_timerBit); }

        void FreeLocked(Timer* timer)
        {
            const u32 generation = timer->Generation + 1;
            *timer = {};
            timer->Generation = generation;
        }

        u64 DueAfter(Runtime::EventQueue::Queue* queue, u32 ms) { return Runtime::EventQueue::Now(queue) + (u64)ms * 1000; }

        // On a pool thread. Work and Context don't change while the timer runs.
        void RunTimer(void* data)
        {
            Timer* timer = (Timer*)data;
            tls_runningTimer = (u32)(timer - g_timers);
            if (timer->Work) timer->Work(timer->Context);
            tls_runningTimer = UINT32_MAX;
            // The backend drops the completion of a task that cancelled itself, so the timer ends here.
            SLockAcquire(&g_lock);
            if (timer->State == TimerState::Canceled && timer->CanceledItself) FreeLocked(timer);
            SLockRelease(&g_lock);
        }

        // On the frame thread, as the backend's completion.
        void CompleteTimer(void* data)
        {
            Timer* timer = (Timer*)data;
            SLockAcquire(&g_lock);
            if (timer->State != TimerState::Running)
            {
                SLockRelease(&g_lock);
                return;
            }
            timer->State = TimerState::Completing;
            timer->Task = InvalidHandle;
            const CompletionFn done = timer->Done;
            void* context = timer->Context;
            const u32 generation = timer->Generation;
            SLockRelease(&g_lock);

            if (done) done(context);

            SLockAcquire(&g_lock);
            if (timer->Generation == generation && timer->State == TimerState::Completing)
            {
                if (timer->PeriodMs)
                {
                    timer->State = TimerState::Waiting;
                    timer->DueUs = DueAfter(timer->Completions, timer->PeriodMs);
                }
                else FreeLocked(timer);
            }
            SLockRelease(&g_lock);
        }

        Handle Schedule(Fn work, CompletionFn done, void* context, u32 delayMs, u32 periodMs)
        {
            Runtime::EventQueue::Queue* queue = Runtime::EventQueue::Current();
            if (!queue || !Runtime::EventQueue::HasVirtualTime(queue) || (!delayMs && !periodMs))
                return Backend::Submit(work, done, context, delayMs, periodMs);

            SLockAcquire(&g_lock);
            for (u32 i = 0; i < c_maxTimers; ++i)
            {
                Timer* timer = &g_timers[i];
                if (timer->State != TimerState::Free) continue;
                timer->Work = work;
                timer->Done = done;
                timer->Context = context;
                timer->Completions = queue;
                timer->DueUs = DueAfter(queue, delayMs);
                timer->PeriodMs = periodMs;
                timer->State = TimerState::Waiting;
                const Handle handle = { i | c_timerBit, timer->Generation };
                SLockRelease(&g_lock);
                return handle;
            }
            SLockRelease(&g_lock);
            return InvalidHandle;
        }

        void CancelTimer(Handle h)
        {
            const u32 index = h.Index & ~c_timerBit;
            if (index >= c_maxTimers) return;
            Timer* timer = &g_timers[index];
            SLockAcquire(&g_lock);
            if (timer->Generation != h.Generation)
            {
                SLockRelease(&g_lock);
                return;
            }
            switch (timer->State)
            {
            case TimerState::Waiting:
            case TimerState::Completing: FreeLocked(timer); break;
            case TimerState::Running:
            {
                const Handle task = timer->Task;
                const bool itself = tls_runningTimer == index;
                timer->State = TimerState::Canceled;
                timer->CanceledItself = itself;
                SLockRelease(&g_lock);
                Backend::Cancel(task);
                if (itself) return;
                // The work has returned and its completion is dropped.
                SLockAcquire(&g_lock);
                if (timer->Generation == h.Generation && timer->State == TimerState::Canceled) FreeLocked(timer);
                break;
            }
            default: break;
            }
            SLockRelease(&g_lock);
        }
    }

    Handle Submit(Fn work, CompletionFn done, void* context) { return Backend::Submit(work, done, context, 0, 0); }

    Handle SubmitDelayed(Fn work, CompletionFn done, void* context, u32 delayMs) { return Schedule(work, done, context, delayMs, 0); }

    Handle SubmitPeriodic(Fn work, CompletionFn done, void* context, u32 periodMs) { return Schedule(work, done, context, periodMs, periodMs); }

    void Cancel(Handle h)
    {
        if (IsTimer(h)) CancelTimer(h);
        else Backend::Cancel(h);
    }

    u32 InFlight(Runtime::EventQueue::Queue* queue) { return Backend::InFlight(queue); }

    void Internal::Advance(Runtime::EventQueue::Queue* queue)
    {
        if (!Runtime::EventQueue::HasVirtualTime(queue)) return;
        const u64 now = Runtime::EventQueue::Now(queue);
        for (u32 i = 0; i < c_maxTimers; ++i)
        {
            Timer* timer = &g_timers[i];
            // Held across Submit, so a Cancel on another thread finds the timer waiting or with its
            // task, never in between. The backends don't hold their locks while running work.
            SLockAcquire(&g_lock);
            if (timer->State == TimerState::Waiting && timer->Completions == queue && timer->DueUs <= now)
            {
                const Handle task = Backend::Submit(RunTimer, CompleteTimer, timer, 0, 0);
                // The backend is full or shutting down: try again next frame.
                if (IsValid(task))
                {
                    timer->State = TimerState::Running;
                    timer->Task = task;
                }
            }
            SLockRelease(&g_lock);
        }
    }

    u32 Internal::Waiting(Runtime::EventQueue::Queue* queue, u64* nextDueUs)
    {
        u32 count = 0;
        u64 next = UINT64_MAX;
        SLockAcquire(&g_lock);
        for (const Timer& timer : g_timers)
        {
            if (timer.State != TimerState::Waiting || timer.Completions != queue) continue;
            if (!timer.PeriodMs) ++count;
            if (timer.DueUs < next) next = timer.DueUs;
        }
        SLockRelease(&g_lock);
        if (nextDueUs) *nextDueUs = next;
        return count;
    }

    // Runs after App::Shutdown, before the context's arenas are released, so no work may outlive it.
    void Internal::ReleaseQueue(Runtime::EventQueue::Queue* queue)
    {
        for (u32 i = 0; i < c_maxTimers; ++i)
        {
            SLockAcquire(&g_lock);
            const Timer& timer = g_timers[i];
            const bool owned = timer.State != TimerState::Free && timer.Completions == queue;
            const Handle handle = { i | c_timerBit, timer.Generation };
            SLockRelease(&g_lock);
            if (owned) CancelTimer(handle);
        }
        Backend::ReleaseQueue(queue);
    }
}
