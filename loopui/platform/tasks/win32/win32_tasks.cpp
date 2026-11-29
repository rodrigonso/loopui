#include "loopui/pch_platform.h"
#include "loopui/platform/tasks/tasks_internal.h"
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
            ES_Completing = 4,
            ES_Canceled = 5,
        };

        struct Entry
        {
            Fn Work;
            CompletionFn Completion;
            void* Context;
            Runtime::EventQueue::Queue* Completions;
            PTP_TIMER Timer;
            // Tasks without a delay run as threadpool work: a timer due now still waits for the next
            // timer tick, which is up to ~15 ms.
            PTP_WORK WorkItem;
            bool Immediate;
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
        thread_local u32 tls_currentGeneration = 0;
        thread_local bool tls_canceledItself = false;

        bool IsShuttingDown(TaskSystem* sys) { return !sys || ::InterlockedCompareExchange(&sys->ShuttingDown, 0, 0) != 0; }

        u32 AllocateEntryLocked(TaskSystem* sys)
        {
            if (sys->FreeCount == 0) return UINT32_MAX;
            sys->FreeCount--;
            return sys->FreeList[sys->FreeCount];
        }

        // Caller holds sys->Lock and has ensured no callback or completion still owns this entry.
        void FreeEntryLocked(TaskSystem* sys, u32 idx)
        {
            Entry* e = &sys->Entries[idx];
            e->Generation++;
            e->Work = nullptr;
            e->Completion = nullptr;
            e->Context = nullptr;
            e->Completions = nullptr;
            e->PeriodMs = 0;
            e->Immediate = false;
            ::InterlockedExchange(&e->State, ES_Free);
            sys->FreeList[sys->FreeCount] = idx;
            sys->FreeCount++;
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

        void RunEntry(u32 idx)
        {
            TaskSystem* sys = g_taskSystem;
            if (!sys || idx >= c_maxEntries) return;

            Fn workFn = nullptr;
            void* ctx = nullptr;
            Runtime::EventQueue::Queue* completions = nullptr;
            u32 gen = 0;

            ::AcquireSRWLockExclusive(&sys->Lock);
            Entry* e = &sys->Entries[idx];
            if (!IsShuttingDown(sys) && e->State == ES_Armed)
            {
                ::InterlockedExchange(&e->State, ES_Running);
                workFn = e->Work;
                ctx = e->Context;
                completions = e->Completions;
                gen = e->Generation;
            }
            ::ReleaseSRWLockExclusive(&sys->Lock);

            if (!completions) return;

            bool canceledItself = false;
            if (workFn)
            {
                tls_currentEntryIndex = idx;
                tls_currentGeneration = gen;
                tls_canceledItself = false;
                workFn(ctx);
                canceledItself = tls_canceledItself;
                tls_currentEntryIndex = UINT32_MAX;
                tls_currentGeneration = 0;
                tls_canceledItself = false;
            }

            bool postCompletion = false;
            ::AcquireSRWLockExclusive(&sys->Lock);
            e = &sys->Entries[idx];
            if (e->Generation == gen)
            {
                if (!IsShuttingDown(sys) && e->State == ES_Running)
                {
                    ::InterlockedExchange(&e->State, ES_Pending);
                    postCompletion = true;
                }
                else if (e->State == ES_Canceled && canceledItself)
                {
                    FreeEntryLocked(sys, idx);
                }
            }
            ::ReleaseSRWLockExclusive(&sys->Lock);

            if (postCompletion)
            {
                Runtime::EventQueue::Call(completions, Complete, PackCompletion(idx, gen));
            }
        }

        void CALLBACK TimerCallback(PTP_CALLBACK_INSTANCE, PVOID context, PTP_TIMER) { RunEntry((u32)(uintptr_t)context); }
        void CALLBACK WorkCallback(PTP_CALLBACK_INSTANCE, PVOID context, PTP_WORK) { RunEntry((u32)(uintptr_t)context); }

        // Waits for an entry's callback to finish, dropping it if it hasn't started.
        void WaitForCallbacks(PTP_TIMER timer, PTP_WORK work, bool immediate)
        {
            if (immediate && work != nullptr) ::WaitForThreadpoolWorkCallbacks(work, TRUE);
            else if (timer != nullptr) ::WaitForThreadpoolTimerCallbacks(timer, TRUE);
        }

        Handle SubmitInternal(Fn work, CompletionFn done, void* context, u32 firstFireMs, u32 periodMs)
        {
            TaskSystem* sys = g_taskSystem;
            if (!sys) return InvalidHandle;
            Runtime::EventQueue::Queue* completions = Runtime::EventQueue::Current();
            S_FAIL_IF(!completions, S("Tasks are submitted from a context's frame thread"));

            ::AcquireSRWLockExclusive(&sys->Lock);
            if (IsShuttingDown(sys))
            {
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return InvalidHandle;
            }

            u32 idx = AllocateEntryLocked(sys);
            if (idx == UINT32_MAX)
            {
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return InvalidHandle;
            }

            Entry* e = &sys->Entries[idx];
            const bool immediate = firstFireMs == 0 && periodMs == 0;
            if (immediate && e->WorkItem == nullptr)
            {
                e->WorkItem = ::CreateThreadpoolWork(WorkCallback, (PVOID)(uintptr_t)idx, nullptr);
                if (e->WorkItem == nullptr)
                {
                    sys->FreeList[sys->FreeCount] = idx;
                    sys->FreeCount++;
                    ::ReleaseSRWLockExclusive(&sys->Lock);
                    return InvalidHandle;
                }
            }
            if (!immediate && e->Timer == nullptr)
            {
                e->Timer = ::CreateThreadpoolTimer(TimerCallback, (PVOID)(uintptr_t)idx, nullptr);
                if (e->Timer == nullptr)
                {
                    sys->FreeList[sys->FreeCount] = idx;
                    sys->FreeCount++;
                    ::ReleaseSRWLockExclusive(&sys->Lock);
                    return InvalidHandle;
                }
            }

            e->Work = work;
            e->Completion = done;
            e->Context = context;
            e->Completions = completions;
            e->PeriodMs = periodMs;
            e->Immediate = immediate;
            const u32 generation = e->Generation;
            ::InterlockedExchange(&e->State, ES_Armed);

            if (immediate) ::SubmitThreadpoolWork(e->WorkItem);
            else
            {
                FILETIME ft = RelativeFileTime(firstFireMs);
                ::SetThreadpoolTimer(e->Timer, &ft, 0, 0);
            }
            ::ReleaseSRWLockExclusive(&sys->Lock);

            Handle h = { idx, generation };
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

        PTP_TIMER timers[c_maxEntries] = {};
        u32 timerCount = 0;
        PTP_WORK works[c_maxEntries] = {};
        u32 workCount = 0;

        ::AcquireSRWLockExclusive(&sys->Lock);
        for (u32 i = 0; i < c_maxEntries; i++)
        {
            Entry* e = &sys->Entries[i];
            if (e->State != ES_Free)
            {
                ::InterlockedExchange(&e->State, ES_Canceled);
            }
            if (e->Timer != nullptr)
            {
                timers[timerCount++] = e->Timer;
                e->Timer = nullptr;
            }
            if (e->WorkItem != nullptr)
            {
                works[workCount++] = e->WorkItem;
                e->WorkItem = nullptr;
            }
        }
        ::ReleaseSRWLockExclusive(&sys->Lock);

        for (u32 i = 0; i < timerCount; i++)
        {
            ::SetThreadpoolTimer(timers[i], nullptr, 0, 0);
            ::WaitForThreadpoolTimerCallbacks(timers[i], TRUE);
            ::CloseThreadpoolTimer(timers[i]);
        }
        // Work not yet started is dropped; work that has started sees ES_Canceled when it returns.
        for (u32 i = 0; i < workCount; i++)
        {
            ::WaitForThreadpoolWorkCallbacks(works[i], TRUE);
            ::CloseThreadpoolWork(works[i]);
        }

        g_taskSystem = nullptr;
    }

    namespace
    {
        void Complete(void* data)
        {
            TaskSystem* sys = g_taskSystem;
            const u32 idx = (u32)((uintptr_t)data >> 32);
            const u32 generation = (u32)(uintptr_t)data;
            if (!sys || idx >= c_maxEntries) return;

            CompletionFn doneFn = nullptr;
            void* ctx = nullptr;
            u32 periodMs = 0;

            ::AcquireSRWLockExclusive(&sys->Lock);
            Entry* e = &sys->Entries[idx];
            if (e->Generation != generation)
            {
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return;
            }

            if (e->State == ES_Canceled)
            {
                FreeEntryLocked(sys, idx);
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return;
            }

            if (e->State != ES_Pending)
            {
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return;
            }

            ::InterlockedExchange(&e->State, ES_Completing);
            doneFn = e->Completion;
            ctx = e->Context;
            periodMs = e->PeriodMs;
            ::ReleaseSRWLockExclusive(&sys->Lock);

            if (doneFn)
            {
                doneFn(ctx);
            }

            ::AcquireSRWLockExclusive(&sys->Lock);
            e = &sys->Entries[idx];
            if (e->Generation != generation)
            {
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return;
            }

            if (e->State == ES_Completing && periodMs > 0 && !IsShuttingDown(sys) && e->Timer != nullptr)
            {
                ::InterlockedExchange(&e->State, ES_Armed);
                FILETIME ft = RelativeFileTime(periodMs);
                ::SetThreadpoolTimer(e->Timer, &ft, 0, 0);
                ::ReleaseSRWLockExclusive(&sys->Lock);
                return;
            }

            FreeEntryLocked(sys, idx);
            ::ReleaseSRWLockExclusive(&sys->Lock);
        }
    }

    Handle Backend::Submit(Fn work, CompletionFn done, void* context, u32 delayMs, u32 periodMs)
    {
        return SubmitInternal(work, done, context, delayMs, periodMs);
    }

    void Backend::Cancel(Handle h)
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys || h.Index >= c_maxEntries) return;

        PTP_TIMER timer = nullptr;
        PTP_WORK work = nullptr;
        bool immediate = false;
        EntryState priorState = ES_Free;
        bool selfCancel = false;

        ::AcquireSRWLockExclusive(&sys->Lock);
        Entry* e = &sys->Entries[h.Index];
        if (e->Generation != h.Generation || e->State == ES_Free || e->State == ES_Canceled)
        {
            ::ReleaseSRWLockExclusive(&sys->Lock);
            return;
        }

        priorState = (EntryState)e->State;
        ::InterlockedExchange(&e->State, ES_Canceled);
        timer = e->Timer;
        work = e->WorkItem;
        immediate = e->Immediate;
        selfCancel = tls_currentEntryIndex == h.Index && tls_currentGeneration == h.Generation;
        if (selfCancel)
        {
            tls_canceledItself = true;
        }
        ::ReleaseSRWLockExclusive(&sys->Lock);

        if (!immediate && timer != nullptr) ::SetThreadpoolTimer(timer, nullptr, 0, 0);
        // Also during shutdown: App::Shutdown frees what a task reads once Cancel returns. A task
        // cancelling itself can't wait for its own callback, which frees the entry as it returns.
        if (!selfCancel) WaitForCallbacks(timer, work, immediate);

        if (selfCancel || priorState == ES_Pending || priorState == ES_Completing)
        {
            return;
        }

        ::AcquireSRWLockExclusive(&sys->Lock);
        e = &sys->Entries[h.Index];
        if (e->Generation == h.Generation && e->State == ES_Canceled)
        {
            FreeEntryLocked(sys, h.Index);
        }
        ::ReleaseSRWLockExclusive(&sys->Lock);
    }

    u32 Backend::InFlight(Runtime::EventQueue::Queue* queue)
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys) return 0;
        u32 count = 0;
        ::AcquireSRWLockShared(&sys->Lock);
        for (const Entry& e : sys->Entries)
        {
            if (e.Completions == queue && e.PeriodMs == 0 && e.State != ES_Free) count++;
        }
        ::ReleaseSRWLockShared(&sys->Lock);
        return count;
    }

    // Runs after App::Shutdown, before the context's arenas are released, so no work may outlive it.
    void Backend::ReleaseQueue(Runtime::EventQueue::Queue* queue)
    {
        TaskSystem* sys = g_taskSystem;
        if (!sys) return;
        for (u32 idx = 0; idx < c_maxEntries; idx++)
        {
            Handle handle = InvalidHandle;
            PTP_TIMER timer = nullptr;
            PTP_WORK work = nullptr;
            bool immediate = false;

            ::AcquireSRWLockExclusive(&sys->Lock);
            Entry* e = &sys->Entries[idx];
            if (e->State != ES_Free && e->Completions == queue)
            {
                handle = { idx, e->Generation };
                timer = e->Timer;
                work = e->WorkItem;
                immediate = e->Immediate;
            }
            ::ReleaseSRWLockExclusive(&sys->Lock);

            if (!IsValid(handle)) continue;

            Backend::Cancel(handle);
            // A task that cancelled itself may still be running, and frees itself when it returns.
            WaitForCallbacks(timer, work, immediate);

            ::AcquireSRWLockExclusive(&sys->Lock);
            e = &sys->Entries[idx];
            if (e->Generation == handle.Generation && e->State == ES_Canceled) FreeEntryLocked(sys, idx);
            ::ReleaseSRWLockExclusive(&sys->Lock);
        }
    }

    bool IsCanceled()
    {
        TaskSystem* sys = g_taskSystem;
        u32 idx = tls_currentEntryIndex;
        if (!sys || idx >= c_maxEntries) return false;
        return ::InterlockedCompareExchange(&sys->Entries[idx].State, 0, 0) == ES_Canceled;
    }
}
