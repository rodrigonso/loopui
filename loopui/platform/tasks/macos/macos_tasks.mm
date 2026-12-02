#include "loopui/pch_platform.h"

#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>

#include "loopui/platform/tasks/tasks_internal.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/runtime.h"

#if !__has_feature(objc_arc)
#error "The macOS tasks backend requires Objective-C ARC."
#endif

namespace Tasks
{
    namespace
    {
        void DispatchFire(u32 index, u32 generation);
    }
}

@interface LoopUITaskNative : NSObject
@property(nonatomic, strong) dispatch_source_t Source;
@property(nonatomic, strong) dispatch_group_t CancellationGroup;
- (instancetype)initWithIndex:(u32)index generation:(u32)generation delayMs:(u32)delayMs;
- (void)start;
- (void)cancel;
- (void)waitForCancellation;
@end

@implementation LoopUITaskNative
{
    u32 _Index;
    u32 _Generation;
}

- (instancetype)initWithIndex:(u32)index generation:(u32)generation delayMs:(u32)delayMs
{
    self = [super init];
    if (!self) return nil;

    _Index = index;
    _Generation = generation;
    _CancellationGroup = dispatch_group_create();
    if (!_CancellationGroup) return nil;

    if (delayMs == 0) return self;

    dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    _Source = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
    if (!_Source) return nil;

    dispatch_group_enter(_CancellationGroup);

    __weak LoopUITaskNative* weakSelf = self;
    dispatch_source_set_event_handler(_Source, ^{
        LoopUITaskNative* strongSelf = weakSelf;
        if (!strongSelf) return;

        dispatch_source_cancel(strongSelf.Source);
        Tasks::DispatchFire(index, generation);
    });

    dispatch_group_t cancellationGroup = _CancellationGroup;
    dispatch_source_set_cancel_handler(_Source, ^{
        dispatch_group_leave(cancellationGroup);
    });

    const u64 delayNs = (u64)delayMs * (u64)NSEC_PER_MSEC;
    dispatch_source_set_timer(_Source, dispatch_time(DISPATCH_TIME_NOW, (i64)delayNs), DISPATCH_TIME_FOREVER, (u64)NSEC_PER_MSEC);
    return self;
}

- (void)start
{
    if (_Source)
    {
        dispatch_activate(_Source);
        return;
    }

    const u32 index = _Index;
    const u32 generation = _Generation;
    dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    dispatch_group_async(_CancellationGroup, queue, ^{
        Tasks::DispatchFire(index, generation);
    });
}

- (void)cancel
{
    if (_Source) dispatch_source_cancel(_Source);
}

- (void)waitForCancellation
{
    dispatch_group_wait(_CancellationGroup, DISPATCH_TIME_FOREVER);
}

@end

namespace Tasks
{
    namespace
    {
        constexpr u32 c_maxEntries = 64;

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
            Runtime::EventQueue::Queue* Completions;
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

        bool IsShuttingDown(TaskSystem* system) { return !system || SAtomicLoad(&system->ShuttingDown) != 0; }

        void ReleaseNative(void* handle)
        {
            if (!handle) return;
            LoopUITaskNative* native = (__bridge_transfer LoopUITaskNative*)handle;
            (void)native;
        }

        void* RetainNative(LoopUITaskNative* native) { return (__bridge_retained void*)native; }

        u32 AllocateEntryLocked(TaskSystem* system)
        {
            if (system->FreeCount == 0) return UINT32_MAX;
            system->FreeCount--;
            return system->FreeList[system->FreeCount];
        }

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
        void Complete(void* data);

        void QueueCompletion(Runtime::EventQueue::Queue* completions, u32 index, u32 generation)
        {
            Runtime::EventQueue::Call(completions, Complete, (void*)(((uintptr_t)index << 32) | generation));
        }

        void DispatchFire(u32 index, u32 generation)
        {
            TaskSystem* system = g_taskSystem;
            if (!system || index >= c_maxEntries) return;

            Fn work = nullptr;
            void* context = nullptr;

            SLockAcquire(&system->Lock);
            Entry* entry = &system->Entries[index];
            if (entry->Generation == generation && entry->State == ES_Armed && !IsShuttingDown(system))
            {
                entry->State = ES_Running;
                work = entry->Work;
                context = entry->Context;
            }
            SLockRelease(&system->Lock);

            if (work)
            {
                tls_currentEntryIndex = index;
                tls_currentGeneration = generation;
                work(context);
                tls_currentEntryIndex = UINT32_MAX;
                tls_currentGeneration = 0;
            }

            void* nativeToRelease = nullptr;

            SLockAcquire(&system->Lock);
            entry = &system->Entries[index];
            if (entry->Generation == generation)
            {
                if (!IsShuttingDown(system) && entry->State == ES_Running)
                {
                    entry->State = ES_Pending;
                    QueueCompletion(entry->Completions, index, generation);
                }
                else if (entry->State == ES_Canceled)
                {
                    nativeToRelease = FreeEntryLocked(system, index);
                }
            }
            SLockRelease(&system->Lock);

            ReleaseNative(nativeToRelease);
        }

        Handle SubmitInternal(Fn work, CompletionFn done, void* context, u32 delayMs, u32 periodMs)
        {
            TaskSystem* system = g_taskSystem;
            if (!system || IsShuttingDown(system)) return InvalidHandle;
            Runtime::EventQueue::Queue* completions = Runtime::EventQueue::Current();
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
            LoopUITaskNative* native = [[LoopUITaskNative alloc] initWithIndex:index generation:generation delayMs:delayMs];
            if (!native)
            {
                system->FreeList[system->FreeCount] = index;
                system->FreeCount++;
                SLockRelease(&system->Lock);
                return InvalidHandle;
            }

            entry->Work = work;
            entry->Completion = done;
            entry->Context = context;
            entry->Completions = completions;
            entry->Native = RetainNative(native);
            entry->PeriodMs = periodMs;
            entry->State = ES_Armed;
            [native start];
            SLockRelease(&system->Lock);

            return { index, generation };
        }
    }

    void Initialize(SArena* permanentArena)
    {
        TaskSystem* system = SArena_PushAndZeroStruct(permanentArena, TaskSystem);
        for (u32 i = 0; i < c_maxEntries; i++)
        {
            system->FreeList[i] = i;
        }
        system->FreeCount = c_maxEntries;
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
            if (entry->State != ES_Free)
            {
                entry->State = ES_Canceled;
            }
            if (entry->Native)
            {
                natives[nativeCount++] = entry->Native;
                entry->Native = nullptr;
            }
        }
        SLockRelease(&system->Lock);

        for (u32 i = 0; i < nativeCount; i++)
        {
            LoopUITaskNative* native = (__bridge LoopUITaskNative*)natives[i];
            [native cancel];
        }
        for (u32 i = 0; i < nativeCount; i++)
        {
            LoopUITaskNative* native = (__bridge_transfer LoopUITaskNative*)natives[i];
            [native waitForCancellation];
        }

        g_taskSystem = nullptr;
    }

    namespace
    {
        void Complete(void* data)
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
                ReleaseNative(nativeToRelease);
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

            if (completion)
            {
                completion(context);
            }

            SLockAcquire(&system->Lock);
            entry = &system->Entries[index];
            if (entry->Generation != generation)
            {
                SLockRelease(&system->Lock);
                return;
            }

            if (entry->State == ES_Completing && periodMs > 0 && !IsShuttingDown(system))
            {
                LoopUITaskNative* nextNative = [[LoopUITaskNative alloc] initWithIndex:index generation:generation delayMs:periodMs];
                if (nextNative)
                {
                    nativeToRelease = entry->Native;
                    entry->Native = RetainNative(nextNative);
                    entry->State = ES_Armed;
                    [nextNative start];
                    SLockRelease(&system->Lock);
                    ReleaseNative(nativeToRelease);
                    return;
                }
            }

            nativeToRelease = FreeEntryLocked(system, index);
            SLockRelease(&system->Lock);
            ReleaseNative(nativeToRelease);
        }
    }

    Handle Backend::Submit(Fn work, CompletionFn done, void* context, u32 delayMs, u32 periodMs)
    {
        return SubmitInternal(work, done, context, delayMs, periodMs);
    }

    void Backend::Cancel(Handle handle)
    {
        TaskSystem* system = g_taskSystem;
        if (!system || handle.Index >= c_maxEntries) return;

        LoopUITaskNative* native = nil;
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
        if (entry->Native)
        {
            native = (__bridge LoopUITaskNative*)entry->Native;
        }
        selfCancel = tls_currentEntryIndex == handle.Index && tls_currentGeneration == handle.Generation;
        SLockRelease(&system->Lock);

        [native cancel];
        // Also during shutdown: App::Shutdown frees what a task reads once Cancel returns.
        if (selfCancel)
        {
            return;
        }

        [native waitForCancellation];

        if (priorState == ES_Pending || priorState == ES_Completing)
        {
            return;
        }

        void* nativeToRelease = nullptr;
        SLockAcquire(&system->Lock);
        entry = &system->Entries[handle.Index];
        if (entry->Generation == handle.Generation && entry->State == ES_Canceled)
        {
            nativeToRelease = FreeEntryLocked(system, handle.Index);
        }
        SLockRelease(&system->Lock);
        ReleaseNative(nativeToRelease);
    }

    u32 Backend::InFlight(Runtime::EventQueue::Queue* queue)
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
    void Backend::ReleaseQueue(Runtime::EventQueue::Queue* queue)
    {
        TaskSystem* system = g_taskSystem;
        if (!system) return;
        for (u32 index = 0; index < c_maxEntries; index++)
        {
            SLockAcquire(&system->Lock);
            Entry* entry = &system->Entries[index];
            const bool owned = entry->State != ES_Free && entry->Completions == queue;
            const Handle handle = { index, entry->Generation };
            LoopUITaskNative* native = owned && entry->Native ? (__bridge LoopUITaskNative*)entry->Native : nil;
            SLockRelease(&system->Lock);
            if (!owned) continue;

            Backend::Cancel(handle);
            // A task that cancelled itself may still be running, and frees itself when it returns.
            [native cancel];
            [native waitForCancellation];
            void* nativeToRelease = nullptr;
            SLockAcquire(&system->Lock);
            if (entry->Generation == handle.Generation && entry->State == ES_Canceled) nativeToRelease = FreeEntryLocked(system, index);
            SLockRelease(&system->Lock);
            ReleaseNative(nativeToRelease);
        }
    }

    bool IsCanceled()
    {
        TaskSystem* system = g_taskSystem;
        const u32 index = tls_currentEntryIndex;
        if (!system || index >= c_maxEntries) return false;

        bool canceled = false;
        SLockAcquire(&system->Lock);
        Entry* entry = &system->Entries[index];
        canceled = entry->Generation == tls_currentGeneration && entry->State == ES_Canceled;
        SLockRelease(&system->Lock);
        return canceled;
    }
}
