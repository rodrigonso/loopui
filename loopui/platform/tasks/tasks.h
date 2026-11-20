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
    // completion. Returns immediately during shutdown, since process exit abandons background
    // work anyway.
    //
    // Must NOT be called from inside its own Fn or CompletionFn — self-deadlock.
    void Cancel(Handle h);

    bool IsCanceled();

    u32 InFlight(Runtime::EventQueue::Queue* queue);

    void Initialize(SArena* permanentArena);
    void BeginShutdown();
    void Shutdown();

    namespace Internal
    {
        void ReleaseQueue(Runtime::EventQueue::Queue* queue);
    }
}

// Backend contract — a new platform must uphold all five:
//
//   1. Bump the generation on free, so a stale Handle cannot address a recycled slot.
//   2. Cancel waits for in-flight work, except during shutdown where it must not.
//   3. Exactly one completion per fire. If cancellation races an already-queued completion,
//      the slot must survive until Complete() frees it, or it double-frees.
//   4. Periodic tasks rearm in Complete(), not when the work finishes.
//   5. Publish the executing entry index in thread-local state for IsCanceled().
