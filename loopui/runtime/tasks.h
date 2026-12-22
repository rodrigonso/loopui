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

    void Cancel(Handle h);

    bool IsCanceled();

    // Marks work the app runs itself, such as on its own thread or in a child process, as in progress,
    // so automation waits for it as it does for tasks and requests, and names it if a wait times out.
    // Begin on the frame thread; `name` must stay valid until End. End from any thread, after handing
    // the result back: the work counts as finished from the next frame. Both ignore a full table.
    Handle Begin(const SChar* name);
    void End(Handle h);
}
