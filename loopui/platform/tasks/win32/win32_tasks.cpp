#include "loopui/pch_platform.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/runtime.h"

namespace Tasks
{
    namespace
    {
        constexpr u32 c_maxEntries = 64;

        enum EntryState : LONG
        {
            ES_Free = 0,
            ES_Armed = 1,
            ES_Running = 2,
            ES_Pending = 3,
            ES_Canceled = 4,
        };

        struct Entry
        {
            Fn Work;
            CompletionFn Completion;
            void* Context;
            Runtime::EventQueue::Queue* Completions;
            PTP_TIMER Timer;
            u32 PeriodMs;
            u32 Generation;
            volatile LONG State;
        };

        struct TaskSystem
        {
            Entry Entries[c_maxEntries];
            u32 FreeList[c_maxEntries];
            u32 FreeCount;
            volatile LONG ShuttingDown;
            RTL_SRWLOCK Lock;
        };
        TaskSystem* g_taskSystem = nullptr;

        thread_local u32 tls_currentEntryIndex = UINT32_MAX;
        thread_local bool tls_canceledItself = false;

        u32 AllocateEntry(TaskSystem* sys)
        {
            ::AcquireSRWLockExclusive(&sys->Lock);
            if (sys->FreeCount == 0)
            {
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return UINT32_MAX;
            }
            sys->FreeCount--;
            u32 idx = sys->FreeList[sys->FreeCount];
            ::ReleaseSRWLockExclusive(&sys->Lock);
            return idx;
        }

        void ReleaseEntry(TaskSystem* sys, u32 idx)
        {
            ::AcquireSRWLockExclusive(&sys->Lock);
            sys->FreeList[sys->FreeCount] = idx;
            sys->FreeCount++;
            ::ReleaseSRWLockExclusive(&sys->Lock);
        }

        // Caller must have already moved the entry to ES_Canceled, or know no callback
        // can race. Bumping Generation makes any late Cancel on a stale handle a no-op.
        void FreeEntry(TaskSystem* sys, u32 idx)
        {
            Entry* e = &sys->Entries[idx];
            e->Generation++;
            e->Work = nullptr;
            e->Completion = nullptr;
            e->Context = nullptr;
            e->Completions = nullptr;
            e->PeriodMs = 0;
            ::InterlockedExchange(&e->State, ES_Free);
            ReleaseEntry(sys, idx);
        }

        FILETIME RelativeFileTime(u32 delayMs)
        {
            LARGE_INTEGER li;
            li.QuadPart = -(LONGLONG)delayMs * 10000LL;
            FILETIME ft;
            ft.dwLowDateTime = li.LowPart;
            ft.dwHighDateTime = (DWORD)li.HighPart;
            return ft;
        }

        static_assert(sizeof(void*) == 8);
        void* PackCompletion(u32 idx, u32 generation) { return (void*)(((uintptr_t)idx << 32) | generation); }
        void Complete(void* data);

        void CALLBACK TimerCallback(PTP_CALLBACK_INSTANCE, PVOID context, PTP_TIMER)
        {
            u32 idx = (u32)(uintptr_t)context;
            TaskSystem* sys = g_taskSystem;
            Entry* e = &sys->Entries[idx];

            LONG prev = ::InterlockedCompareExchange(&e->State, ES_Running, ES_Armed);
            if (prev != ES_Armed) return;

            Fn workFn = e->Work;
            void* ctx = e->Context;
            Runtime::EventQueue::Queue* completions = e->Completions;
            u32 gen = e->Generation;

            bool canceledItself = false;
            if (workFn)
            {
                tls_currentEntryIndex = idx;
                tls_canceledItself = false;
                workFn(ctx);
                canceledItself = tls_canceledItself;
                tls_currentEntryIndex = UINT32_MAX;
                tls_canceledItself = false;
            }

            if (::InterlockedCompareExchange(&sys->ShuttingDown, 0, 0) != 0) return;

            LONG postWork = ::InterlockedCompareExchange(&e->State, ES_Pending, ES_Running);
            if (postWork == ES_Canceled && canceledItself)
            {
                FreeEntry(sys, idx);
                return;
            }
            if (postWork != ES_Running) return;

            Runtime::EventQueue::Call(completions, Complete, PackCompletion(idx, gen));
        }

        Handle SubmitInternal(Fn work, CompletionFn done, void* context, u32 firstFireMs, u32 periodMs)
        {
            TaskSystem* sys = g_taskSystem;
            if (!sys) return InvalidHandle;
            Runtime::EventQueue::Queue* completions = Runtime::EventQueue::Current();
            S_FAIL_IF(!completions, S("Tasks are submitted from a context's frame thread"));

            if (::InterlockedCompareExchange(&sys->ShuttingDown, 0, 0) != 0)
            {
                return InvalidHandle;
            }

            u32 idx = AllocateEntry(sys);
            if (idx == UINT32_MAX)
            {
                return InvalidHandle;
            }

            Entry* e = &sys->Entries[idx];

            if (e->Timer == nullptr)
            {
                e->Timer = ::CreateThreadpoolTimer(TimerCallback, (PVOID)(uintptr_t)idx, nullptr);
                if (e->Timer == nullptr)
                {
                    ReleaseEntry(sys, idx);
                    return InvalidHandle;
                }
            }

            e->Work = work;
            e->Completion = done;
            e->Context = context;
            e->Completions = completions;
            e->PeriodMs = periodMs;
            ::InterlockedExchange(&e->State, ES_Armed);

            FILETIME ft = RelativeFileTime(firstFireMs);
            ::SetThreadpoolTimer(e->Timer, &ft, 0, 0);

            Handle h = { idx, e->Generation };
            return h;
        }
    }

    void Initialize(SArena* permanentArena)
    {
        TaskSystem* sys = SArena_PushAndZeroStruct(permanentArena, TaskSystem);
        for (u32 i = 0; i < c_maxEntries; i++)
        {
            sys->FreeList[i] = i;
        }
        sys->FreeCount = c_maxEntries;
        g_taskSystem = sys;
    }

    void BeginShutdown()
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys) return;
        ::InterlockedExchange(&sys->ShuttingDown, 1);
    }

    void Shutdown()
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys) return;

        BeginShutdown();

        for (u32 i = 0; i < c_maxEntries; i++)
        {
            Entry* e = &sys->Entries[i];
            if (e->Timer == nullptr) continue;

            LONG state = ::InterlockedCompareExchange(&e->State, 0, 0);
            if (state != ES_Free)
            {
                ::InterlockedExchange(&e->State, ES_Canceled);
                ::SetThreadpoolTimer(e->Timer, nullptr, 0, 0);
            }
        }
    }

    namespace
    {
        void Complete(void* data)
        {
            TaskSystem* sys = g_taskSystem;
            const u32 idx = (u32)((uintptr_t)data >> 32);
            const u32 generation = (u32)(uintptr_t)data;
            S_FAIL_IF(idx >= c_maxEntries);

            Entry* e = &sys->Entries[idx];

            if (e->Generation != generation)
            {
                return;
            }

            LONG state = ::InterlockedCompareExchange(&e->State, 0, 0);
            if (state == ES_Canceled)
            {
                FreeEntry(sys, idx);
                return;
            }

            CompletionFn doneFn = e->Completion;
            void* ctx = e->Context;
            u32 periodMs = e->PeriodMs;
            PTP_TIMER timer = e->Timer;

            if (doneFn)
            {
                doneFn(ctx);
            }

            if (periodMs > 0)
            {
                LONG cas = ::InterlockedCompareExchange(&e->State, ES_Armed, ES_Pending);
                if (cas == ES_Pending)
                {
                    FILETIME ft = RelativeFileTime(periodMs);
                    ::SetThreadpoolTimer(timer, &ft, 0, 0);
                    return;
                }
            }

            FreeEntry(sys, idx);
        }
    }

    Handle Submit(Fn work, CompletionFn done, void* context)
    {
        return SubmitInternal(work, done, context, 0, 0);
    }

    Handle SubmitDelayed(Fn work, CompletionFn done, void* context, u32 delayMs)
    {
        return SubmitInternal(work, done, context, delayMs, 0);
    }

    Handle SubmitPeriodic(Fn work, CompletionFn done, void* context, u32 periodMs)
    {
        return SubmitInternal(work, done, context, periodMs, periodMs);
    }

    void Cancel(Handle h)
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys) return;
        if (h.Index >= c_maxEntries) return;

        Entry* e = &sys->Entries[h.Index];

        if (e->Generation != h.Generation) return;

        LONG priorState = ::InterlockedExchange(&e->State, ES_Canceled);

        if (priorState == ES_Free)
        {
            // Raced Complete's free, or a stale handle. Put it back.
            ::InterlockedExchange(&e->State, ES_Free);
            return;
        }

        if (priorState == ES_Canceled)
        {
            return;
        }

        PTP_TIMER timer = e->Timer;
        if (tls_currentEntryIndex == h.Index)
        {
            // Called from the task's own work, which can't wait for itself: the timer callback frees
            // the entry once the work returns.
            if (timer != nullptr) ::SetThreadpoolTimer(timer, nullptr, 0, 0);
            tls_canceledItself = true;
            return;
        }
        if (timer != nullptr)
        {
            ::SetThreadpoolTimer(timer, nullptr, 0, 0);
            if (::InterlockedCompareExchange(&sys->ShuttingDown, 0, 0) == 0)
            {
                // We own the handle's lifetime, so no callback may still be running
                // when the entry is freed and reused.
                ::WaitForThreadpoolTimerCallbacks(timer, TRUE);
            }
            else
            {
                // Teardown abandons workers anyway; don't hold the window open
                // waiting on callbacks that will never be observed.
                return;
            }
        }

        if (priorState == ES_Pending)
        {
            return;
        }

        FreeEntry(sys, h.Index);
    }

    u32 InFlight(Runtime::EventQueue::Queue* queue)
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys) return 0;
        u32 count = 0;
        for (const Entry& e : sys->Entries)
        {
            if (e.Completions == queue && e.PeriodMs == 0 && ::InterlockedCompareExchange((volatile LONG*)&e.State, 0, 0) != ES_Free) count++;
        }
        return count;
    }

    void Internal::ReleaseQueue(Runtime::EventQueue::Queue* queue)
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys || ::InterlockedCompareExchange(&sys->ShuttingDown, 0, 0) != 0) return;
        for (u32 idx = 0; idx < c_maxEntries; idx++)
        {
            Entry* e = &sys->Entries[idx];
            if (e->Completions != queue) continue;
            const Handle handle = { idx, e->Generation };
            Cancel(handle);
            // A task that cancelled itself may still be running, and frees itself when it returns.
            if (e->Generation == handle.Generation && e->Timer) ::WaitForThreadpoolTimerCallbacks(e->Timer, TRUE);
            if (e->Generation == handle.Generation && ::InterlockedCompareExchange(&e->State, 0, 0) == ES_Canceled) FreeEntry(sys, idx);
        }
    }

    bool IsCanceled()
    {
        u32 idx = tls_currentEntryIndex;
        if (idx >= c_maxEntries) return false;
        return ::InterlockedCompareExchange(&g_taskSystem->Entries[idx].State, 0, 0) == ES_Canceled;
    }
}
