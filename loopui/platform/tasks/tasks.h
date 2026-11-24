#pragma once
#include "loopui/core/types/basictypes.h"

#include <stdint.h>

struct SArena;

namespace Runtime::EventQueue
{
    struct Queue;
}

namespace Tasks
{
    typedef void (*Fn)(void* context);

    typedef void (*CompletionFn)(void* context);

    struct Handle
    {
        u32 Index;
        u32 Generation;
    };
    static constexpr Handle InvalidHandle = { UINT32_MAX, 0 };
    inline bool IsValid(Handle h) { return h.Index != UINT32_MAX; }

    // `context` must outlive the completion (one-shot) or the Cancel call (periodic). Periodic
    // tasks rearm only after their completion returns, so work and completion never overlap.
    // Returns InvalidHandle when shutting down or the table is full.
    Handle Submit(Fn work, CompletionFn done, void* context);
    Handle SubmitDelayed(Fn work, CompletionFn done, void* context, u32 delayMs);
    Handle SubmitPeriodic(Fn work, CompletionFn done, void* context, u32 periodMs);

    // Disarms future fires, blocks until any in-flight Fn returns, and drops a pending
    // completion, during shutdown too. Called from the task's own Fn, it doesn't wait: the task
    // ends when Fn returns. After App::Shutdown, the context's remaining tasks are cancelled the
    // same way, so a long Fn should check IsCanceled().
    void Cancel(Handle h);

    bool IsCanceled();

    // Tasks still to finish whose completions go to the queue: running, or waiting on a platform
    // timer. Periodic tasks don't count. A delayed task on a queue with virtual time counts once
    // it is due; until then Internal::Waiting counts it.
    u32 InFlight(Runtime::EventQueue::Queue* queue);

    void Initialize(SArena* permanentArena);
    void BeginShutdown();
    void Shutdown();

    namespace Internal
    {
        // Starts the queue's delayed and periodic tasks that are due on its virtual clock. Each frame.
        void Advance(Runtime::EventQueue::Queue* queue);
        // The queue's delayed tasks waiting on its virtual clock, and when the next of its delayed or
        // periodic tasks is due.
        u32 Waiting(Runtime::EventQueue::Queue* queue, u64* nextDueUs);
        void ReleaseQueue(Runtime::EventQueue::Queue* queue);
    }
}

// Backend contract — a new platform must uphold all five:
//
//   1. Bump the generation on free, so a stale Handle cannot address a recycled slot.
//   2. Cancel waits for in-flight work, during shutdown too, except from the task's own Fn.
//      ReleaseQueue does the same for every task of the queue, including one that cancelled itself.
//   3. Exactly one completion per fire. If cancellation races an already-queued completion,
//      the slot must survive until Complete() frees it, or it double-frees.
//   4. Periodic tasks rearm in Complete(), not when the work finishes.
//   5. Publish the executing entry index in thread-local state for IsCanceled().
