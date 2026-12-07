#pragma once
#include "loopui/core/types/basictypes.h"

#include <stdint.h>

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
}

// Backend contract — a new platform provides scheduling and lifecycle for opaque native
// dispatch handles via Tasks::Backend (see tasks_internal.h). tasks.cpp owns the slot table,
// generation handles, state machine, completion dispatch, self-cancellation, and periodic rearm.
