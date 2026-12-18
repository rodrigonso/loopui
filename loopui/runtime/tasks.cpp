#include "loopui/pch_platform.h"
#include "loopui/runtime/tasks_internal.h"
#include "loopui/platform/tasks/dispatch_internal.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/runtime/event_queue_internal.h"

// Portable task slot table, state machine, completion delivery, and virtual-time timers.
// Platform backends only schedule, disarm, wait on, and release opaque native dispatch handles.
namespace Tasks
{
    namespace
    {
        // Virtual timers keep their handles while waiting without consuming dispatch capacity.
        constexpr u32 c_maxDispatched = 64;
        constexpr u32 c_maxVirtualTimers = 64;
        constexpr u32 c_maxEntries = c_maxDispatched + c_maxVirtualTimers;

        enum EntryState : u32
        {
            ES_Free = 0,
            ES_Waiting,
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
            u64 DueUs;
            u32 PeriodMs;
            u32 Generation;
            EntryState State;
        };

        struct TaskSystem
        {
            Entry Entries[c_maxEntries];
            u32 Dispatched;
            u32 ShuttingDown;
            SLock Lock;
        };

        TaskSystem* g_taskSystem = nullptr;
        thread_local u32 tls_currentEntryIndex = UINT32_MAX;
        thread_local u32 tls_currentGeneration = 0;
        thread_local bool tls_canceledItself = false;

        bool IsShuttingDown(TaskSystem* system) { return !system || SAtomicLoad(&system->ShuttingDown) != 0; }

        bool ArmLocked(TaskSystem* system, u32 index, u32 delayMs)
        {
            if (system->Dispatched == c_maxDispatched) return false;
            Entry& entry = system->Entries[index];
            entry.Native = Backend::Schedule(index, entry.Generation, delayMs);
            if (!entry.Native) return false;
            ++system->Dispatched;
            entry.State = ES_Armed;
            return true;
        }

        bool ScheduleLocked(TaskSystem* system, u32 index, u32 delayMs)
        {
            if (index < c_maxDispatched) return ArmLocked(system, index, delayMs);
            Entry& entry = system->Entries[index];
            entry.DueUs = EventQueue::Now(entry.Completions) + (u64)delayMs * 1000;
            entry.State = ES_Waiting;
            return true;
        }

        void* DetachLocked(TaskSystem* system, Entry& entry)
        {
            void* native = entry.Native;
            entry.Native = nullptr;
            if (native) --system->Dispatched;
            return native;
        }

        void* FreeEntryLocked(TaskSystem* system, u32 index)
        {
            Entry& entry = system->Entries[index];
            void* native = DetachLocked(system, entry);
            const u32 generation = entry.Generation + 1;
            entry = {};
            entry.Generation = generation;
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

            SLockAcquire(&system->Lock);
            Entry* entry = &system->Entries[index];
            if (entry->Generation != generation || entry->State != ES_Pending)
            {
                SLockRelease(&system->Lock);
                return;
            }

            entry->State = ES_Completing;
            const CompletionFn completion = entry->Completion;
            void* context = entry->Context;
            SLockRelease(&system->Lock);

            if (completion) completion(context);

            SLockAcquire(&system->Lock);
            if (entry->Generation != generation || entry->State != ES_Completing)
            {
                SLockRelease(&system->Lock);
                return;
            }

            const bool repeat = entry->PeriodMs && !IsShuttingDown(system);
            void* nativeToRelease = DetachLocked(system, *entry);
            const bool rearmed = repeat && ScheduleLocked(system, index, entry->PeriodMs);
            if (!rearmed) FreeEntryLocked(system, index);
            SLockRelease(&system->Lock);
            Backend::Release(nativeToRelease);
            if (repeat && !rearmed) Log::Warn(S("Tasks: could not rearm a periodic task"));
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

            const bool virtualTimer = delayMs && EventQueue::HasVirtualTime(completions);
            const u32 end = virtualTimer ? c_maxEntries : c_maxDispatched;
            u32 index = virtualTimer ? c_maxDispatched : 0;
            while (index < end && system->Entries[index].State != ES_Free) ++index;
            if (index == end)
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
            if (!ScheduleLocked(system, index, delayMs))
            {
                FreeEntryLocked(system, index);
                SLockRelease(&system->Lock);
                return InvalidHandle;
            }

            SLockRelease(&system->Lock);
            return { index, generation };
        }

        void CancelTask(Handle handle, bool draining)
        {
            TaskSystem* system = g_taskSystem;
            if (!system || handle.Index >= c_maxEntries) return;

            void* native = nullptr;
            bool selfCancel = false;

            SLockAcquire(&system->Lock);
            Entry* entry = &system->Entries[handle.Index];
            if (entry->Generation != handle.Generation || entry->State == ES_Free || (entry->State == ES_Canceled && !draining))
            {
                SLockRelease(&system->Lock);
                return;
            }

            if (entry->State == ES_Waiting)
            {
                FreeEntryLocked(system, handle.Index);
                SLockRelease(&system->Lock);
                return;
            }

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

            // Queued completions carry the generation, so cancellation can reclaim the slot now.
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
    }

    u32 InFlight(EventQueue::Queue* queue)
    {
        TaskSystem* system = g_taskSystem;
        if (!system) return 0;
        u32 count = 0;
        SLockAcquire(&system->Lock);
        for (const Entry& entry : system->Entries)
        {
            if (entry.Completions != queue || !entry.Native) continue;
            if (!entry.PeriodMs || EventQueue::HasVirtualTime(queue)) ++count;
        }
        SLockRelease(&system->Lock);
        return count;
    }

    void Internal::ReleaseQueue(EventQueue::Queue* queue)
    {
        TaskSystem* system = g_taskSystem;
        if (!system) return;
        for (u32 index = 0; index < c_maxEntries; ++index)
        {
            SLockAcquire(&system->Lock);
            const Entry& entry = system->Entries[index];
            const bool owned = entry.State != ES_Free && entry.Completions == queue;
            const Handle handle = { index, entry.Generation };
            SLockRelease(&system->Lock);
            if (owned) CancelTask(handle, true);
        }
    }

    static void Fire(u32 index, u32 generation);

    void Initialize(SArena* permanentArena)
    {
        TaskSystem* system = SArena_Push<TaskSystem>(permanentArena);
        Backend::Initialize(permanentArena, c_maxEntries, Fire);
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

    static void Fire(u32 index, u32 generation)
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

    Handle SubmitDelayed(Fn work, CompletionFn done, void* context, u32 delayMs) { return SubmitTask(work, done, context, delayMs, 0); }

    Handle SubmitPeriodic(Fn work, CompletionFn done, void* context, u32 periodMs) { return SubmitTask(work, done, context, periodMs, periodMs); }

    void Cancel(Handle h) { CancelTask(h, false); }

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

    void Internal::Advance(EventQueue::Queue* queue)
    {
        TaskSystem* system = g_taskSystem;
        if (!EventQueue::HasVirtualTime(queue) || IsShuttingDown(system)) return;
        const u64 now = EventQueue::Now(queue);
        SLockAcquire(&system->Lock);
        bool failed = false;
        for (u32 i = c_maxDispatched; i < c_maxEntries && system->Dispatched < c_maxDispatched; ++i)
        {
            const Entry& entry = system->Entries[i];
            if (entry.State == ES_Waiting && entry.Completions == queue && entry.DueUs <= now && !ArmLocked(system, i, 0))
                failed = true;
        }
        SLockRelease(&system->Lock);
        if (failed) Log::Warn(S("Tasks: could not dispatch a timer; retrying next frame"));
    }

    u32 Internal::Waiting(EventQueue::Queue* queue, u64* nextDueUs)
    {
        u32 count = 0;
        u64 next = UINT64_MAX;
        TaskSystem* system = g_taskSystem;
        if (system)
        {
            SLockAcquire(&system->Lock);
            for (const Entry& entry : system->Entries)
            {
                if (entry.State != ES_Waiting || entry.Completions != queue) continue;
                if (!entry.PeriodMs) ++count;
                if (entry.DueUs < next) next = entry.DueUs;
            }
            SLockRelease(&system->Lock);
        }
        if (nextDueUs) *nextDueUs = next;
        return count;
    }
}
