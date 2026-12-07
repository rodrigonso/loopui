#include "loopui/pch_platform.h"
#include "loopui/platform/tasks/tasks_internal.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/event_queue/event_queue_internal.h"

// Portable task slot table, state machine, completion delivery, and virtual-time timers.
// Platform backends only schedule, disarm, wait on, and release opaque native dispatch handles.
namespace Tasks
{
    namespace
    {
        constexpr u32 c_maxEntries = 64;
        constexpr u32 c_maxTimers = 64;
        constexpr u32 c_timerBit = 0x40000000;

        enum EntryState : u32
        {
            ES_Free = 0,
            ES_Armed,
            ES_Running,
            ES_Pending,
            ES_Completing,
            ES_Canceled,
        };

        struct Entry
        {
            Fn Work;
            CompletionFn Completion;
            void* Context;
            EventQueue::Queue* Completions;
            void* Native;
            u32 PeriodMs;
            u32 Generation;
            EntryState State;
        };

        struct TaskSystem
        {
            Entry Entries[c_maxEntries];
            u32 FreeList[c_maxEntries];
            u32 FreeCount;
            u32 ShuttingDown;
            SLock Lock;
        };

        TaskSystem* g_taskSystem = nullptr;
        thread_local u32 tls_currentEntryIndex = UINT32_MAX;
        thread_local u32 tls_currentGeneration = 0;
        thread_local bool tls_canceledItself = false;

        bool IsShuttingDown(TaskSystem* system) { return !system || SAtomicLoad(&system->ShuttingDown) != 0; }

        u32 AllocateEntryLocked(TaskSystem* system)
        {
            if (system->FreeCount == 0) return UINT32_MAX;
            system->FreeCount--;
            return system->FreeList[system->FreeCount];
        }

        // Caller holds system->Lock and has ensured no callback or completion still owns this entry.
        void* FreeEntryLocked(TaskSystem* system, u32 index)
        {
            Entry* entry = &system->Entries[index];
            void* native = entry->Native;

            entry->Generation++;
            entry->Work = nullptr;
            entry->Completion = nullptr;
            entry->Context = nullptr;
            entry->Completions = nullptr;
            entry->Native = nullptr;
            entry->PeriodMs = 0;
            entry->State = ES_Free;

            system->FreeList[system->FreeCount] = index;
            system->FreeCount++;
            return native;
        }

        static_assert(sizeof(void*) == 8);
        void* PackCompletion(u32 index, u32 generation) { return (void*)(((uintptr_t)index << 32) | generation); }

        void CompleteTask(void* data)
        {
            TaskSystem* system = g_taskSystem;
            const u32 index = (u32)((uintptr_t)data >> 32);
            const u32 generation = (u32)(uintptr_t)data;
            if (!system || index >= c_maxEntries) return;

            CompletionFn completion = nullptr;
            void* context = nullptr;
            u32 periodMs = 0;
            void* nativeToRelease = nullptr;

            SLockAcquire(&system->Lock);
            Entry* entry = &system->Entries[index];
            if (entry->Generation != generation)
            {
                SLockRelease(&system->Lock);
                return;
            }

            if (entry->State == ES_Canceled)
            {
                nativeToRelease = FreeEntryLocked(system, index);
                SLockRelease(&system->Lock);
                Backend::Release(nativeToRelease);
                return;
            }

            if (entry->State != ES_Pending)
            {
                SLockRelease(&system->Lock);
                return;
            }

            entry->State = ES_Completing;
            completion = entry->Completion;
            context = entry->Context;
            periodMs = entry->PeriodMs;
            SLockRelease(&system->Lock);

            if (completion) completion(context);

            SLockAcquire(&system->Lock);
            entry = &system->Entries[index];
            if (entry->Generation != generation)
            {
                SLockRelease(&system->Lock);
                return;
            }

            if (entry->State == ES_Completing && periodMs > 0 && !IsShuttingDown(system))
            {
                void* nextNative = Backend::Schedule(index, generation, periodMs);
                if (nextNative)
                {
                    nativeToRelease = entry->Native;
                    entry->Native = nextNative;
                    entry->State = ES_Armed;
                    SLockRelease(&system->Lock);
                    Backend::Release(nativeToRelease);
                    return;
                }
            }

            nativeToRelease = FreeEntryLocked(system, index);
            SLockRelease(&system->Lock);
            Backend::Release(nativeToRelease);
        }

        Handle SubmitTask(Fn work, CompletionFn done, void* context, u32 delayMs, u32 periodMs)
        {
            TaskSystem* system = g_taskSystem;
            if (!system || IsShuttingDown(system)) return InvalidHandle;
            EventQueue::Queue* completions = EventQueue::Current();
            S_FAIL_IF(!completions, S("Tasks are submitted from a context's frame thread"));

            SLockAcquire(&system->Lock);
            if (IsShuttingDown(system))
            {
                SLockRelease(&system->Lock);
                return InvalidHandle;
            }

            const u32 index = AllocateEntryLocked(system);
            if (index == UINT32_MAX)
            {
                SLockRelease(&system->Lock);
                return InvalidHandle;
            }

            Entry* entry = &system->Entries[index];
            const u32 generation = entry->Generation;
            entry->Work = work;
            entry->Completion = done;
            entry->Context = context;
            entry->Completions = completions;
            entry->PeriodMs = periodMs;
            entry->State = ES_Armed;

            void* native = Backend::Schedule(index, generation, delayMs);
            if (!native)
            {
                entry->Work = nullptr;
                entry->Completion = nullptr;
                entry->Context = nullptr;
                entry->Completions = nullptr;
                entry->PeriodMs = 0;
                entry->State = ES_Free;
                system->FreeList[system->FreeCount] = index;
                system->FreeCount++;
                SLockRelease(&system->Lock);
                return InvalidHandle;
            }

            entry->Native = native;
            SLockRelease(&system->Lock);
            return { index, generation };
        }

        void CancelTask(Handle handle)
        {
            TaskSystem* system = g_taskSystem;
            if (!system || handle.Index >= c_maxEntries) return;

            void* native = nullptr;
            EntryState priorState = ES_Free;
            bool selfCancel = false;

            SLockAcquire(&system->Lock);
            Entry* entry = &system->Entries[handle.Index];
            if (entry->Generation != handle.Generation || entry->State == ES_Free || entry->State == ES_Canceled)
            {
                SLockRelease(&system->Lock);
                return;
            }

            priorState = entry->State;
            entry->State = ES_Canceled;
            native = Backend::Retain(entry->Native);
            selfCancel = tls_currentEntryIndex == handle.Index && tls_currentGeneration == handle.Generation;
            if (selfCancel) tls_canceledItself = true;
            SLockRelease(&system->Lock);

            Backend::Disarm(native);
            if (selfCancel)
            {
                Backend::Release(native);
                return;
            }

            // Also during shutdown: App::Shutdown frees what a task reads once Cancel returns.
            Backend::Wait(native);
            Backend::Release(native);

            if (priorState == ES_Pending || priorState == ES_Completing) return;

            void* nativeToRelease = nullptr;
            SLockAcquire(&system->Lock);
            entry = &system->Entries[handle.Index];
            if (entry->Generation == handle.Generation && entry->State == ES_Canceled)
            {
                nativeToRelease = FreeEntryLocked(system, handle.Index);
            }
            SLockRelease(&system->Lock);
            Backend::Release(nativeToRelease);
        }

        u32 InFlightTasks(EventQueue::Queue* queue)
        {
            TaskSystem* system = g_taskSystem;
            if (!system) return 0;
            u32 count = 0;
            SLockAcquire(&system->Lock);
            for (const Entry& entry : system->Entries)
            {
                if (entry.State != ES_Free && entry.Completions == queue && entry.PeriodMs == 0) count++;
            }
            SLockRelease(&system->Lock);
            return count;
        }

        // Runs after App::Shutdown, before the context's arenas are released, so no work may outlive it.
        void ReleaseTaskQueue(EventQueue::Queue* queue)
        {
            TaskSystem* system = g_taskSystem;
            if (!system) return;
            for (u32 index = 0; index < c_maxEntries; index++)
            {
                SLockAcquire(&system->Lock);
                Entry* entry = &system->Entries[index];
                const bool owned = entry->State != ES_Free && entry->Completions == queue;
                const Handle handle = { index, entry->Generation };
                void* native = owned ? Backend::Retain(entry->Native) : nullptr;
                SLockRelease(&system->Lock);
                if (!owned) continue;

                CancelTask(handle);
                // A task that cancelled itself may still be running, and frees itself when it returns.
                Backend::Disarm(native);
                Backend::Wait(native);
                Backend::Release(native);

                void* nativeToRelease = nullptr;
                SLockAcquire(&system->Lock);
                if (entry->Generation == handle.Generation && entry->State == ES_Canceled)
                {
                    nativeToRelease = FreeEntryLocked(system, index);
                }
                SLockRelease(&system->Lock);
                Backend::Release(nativeToRelease);
            }
        }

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
            EventQueue::Queue* Completions = nullptr;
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

        u64 DueAfter(EventQueue::Queue* queue, u32 ms) { return EventQueue::Now(queue) + (u64)ms * 1000; }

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

        // On the frame thread, as the task's completion.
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
            EventQueue::Queue* queue = EventQueue::Current();
            if (!queue || !EventQueue::HasVirtualTime(queue) || (!delayMs && !periodMs))
                return SubmitTask(work, done, context, delayMs, periodMs);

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
                CancelTask(task);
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

    void Initialize(SArena* permanentArena)
    {
        TaskSystem* system = SArena_PushAndZeroStruct(permanentArena, TaskSystem);
        for (u32 i = 0; i < c_maxEntries; i++) system->FreeList[i] = i;
        system->FreeCount = c_maxEntries;
        Backend::Initialize(permanentArena, c_maxEntries);
        g_taskSystem = system;
    }

    void BeginShutdown()
    {
        TaskSystem* system = g_taskSystem;
        if (!system) return;
        SAtomicStore(&system->ShuttingDown, 1);
    }

    void Shutdown()
    {
        TaskSystem* system = g_taskSystem;
        if (!system) return;

        BeginShutdown();

        void* natives[c_maxEntries] = {};
        u32 nativeCount = 0;

        SLockAcquire(&system->Lock);
        for (u32 i = 0; i < c_maxEntries; i++)
        {
            Entry* entry = &system->Entries[i];
            if (entry->State != ES_Free) entry->State = ES_Canceled;
            if (entry->Native)
            {
                natives[nativeCount++] = entry->Native;
                entry->Native = nullptr;
            }
        }
        SLockRelease(&system->Lock);

        for (u32 i = 0; i < nativeCount; i++) Backend::Disarm(natives[i]);
        for (u32 i = 0; i < nativeCount; i++) Backend::Wait(natives[i]);
        for (u32 i = 0; i < nativeCount; i++) Backend::Release(natives[i]);

        Backend::Shutdown();
        g_taskSystem = nullptr;
    }

    void Internal::Fire(u32 index, u32 generation)
    {
        TaskSystem* system = g_taskSystem;
        if (!system || index >= c_maxEntries) return;

        Fn work = nullptr;
        void* context = nullptr;
        EventQueue::Queue* completions = nullptr;

        SLockAcquire(&system->Lock);
        Entry* entry = &system->Entries[index];
        if (entry->Generation == generation && entry->State == ES_Armed && !IsShuttingDown(system))
        {
            entry->State = ES_Running;
            work = entry->Work;
            context = entry->Context;
            completions = entry->Completions;
        }
        SLockRelease(&system->Lock);

        if (!completions) return;

        bool canceledItself = false;
        if (work)
        {
            tls_currentEntryIndex = index;
            tls_currentGeneration = generation;
            tls_canceledItself = false;
            work(context);
            canceledItself = tls_canceledItself;
            tls_currentEntryIndex = UINT32_MAX;
            tls_currentGeneration = 0;
            tls_canceledItself = false;
        }

        bool postCompletion = false;
        void* nativeToRelease = nullptr;

        SLockAcquire(&system->Lock);
        entry = &system->Entries[index];
        if (entry->Generation == generation)
        {
            if (!IsShuttingDown(system) && entry->State == ES_Running)
            {
                entry->State = ES_Pending;
                postCompletion = true;
            }
            else if (entry->State == ES_Canceled && canceledItself)
            {
                nativeToRelease = FreeEntryLocked(system, index);
            }
        }
        SLockRelease(&system->Lock);

        if (postCompletion) EventQueue::Call(completions, CompleteTask, PackCompletion(index, generation));
        Backend::Release(nativeToRelease);
    }

    Handle Submit(Fn work, CompletionFn done, void* context) { return SubmitTask(work, done, context, 0, 0); }

    Handle SubmitDelayed(Fn work, CompletionFn done, void* context, u32 delayMs) { return Schedule(work, done, context, delayMs, 0); }

    Handle SubmitPeriodic(Fn work, CompletionFn done, void* context, u32 periodMs) { return Schedule(work, done, context, periodMs, periodMs); }

    void Cancel(Handle h)
    {
        if (IsTimer(h)) CancelTimer(h);
        else CancelTask(h);
    }

    bool IsCanceled()
    {
        TaskSystem* system = g_taskSystem;
        const u32 index = tls_currentEntryIndex;
        if (!system || index >= c_maxEntries) return false;

        bool canceled = false;
        SLockAcquire(&system->Lock);
        const Entry* entry = &system->Entries[index];
        canceled = entry->Generation == tls_currentGeneration && entry->State == ES_Canceled;
        SLockRelease(&system->Lock);
        return canceled;
    }

    u32 InFlight(EventQueue::Queue* queue) { return InFlightTasks(queue); }

    void Internal::Advance(EventQueue::Queue* queue)
    {
        if (!EventQueue::HasVirtualTime(queue)) return;
        const u64 now = EventQueue::Now(queue);
        for (u32 i = 0; i < c_maxTimers; ++i)
        {
            Timer* timer = &g_timers[i];
            // Held across Submit, so a Cancel on another thread finds the timer waiting or with its
            // task, never in between. Tasks don't hold their lock while running work.
            SLockAcquire(&g_lock);
            if (timer->State == TimerState::Waiting && timer->Completions == queue && timer->DueUs <= now)
            {
                const Handle task = SubmitTask(RunTimer, CompleteTimer, timer, 0, 0);
                // The task table is full or shutting down: try again next frame.
                if (IsValid(task))
                {
                    timer->State = TimerState::Running;
                    timer->Task = task;
                }
            }
            SLockRelease(&g_lock);
        }
    }

    u32 Internal::Waiting(EventQueue::Queue* queue, u64* nextDueUs)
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

    void Internal::ReleaseQueue(EventQueue::Queue* queue)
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
        ReleaseTaskQueue(queue);
    }
}
