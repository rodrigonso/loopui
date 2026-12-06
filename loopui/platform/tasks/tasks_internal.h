#pragma once
#include "loopui/platform/tasks/tasks.h"

struct SArena;

namespace EventQueue
{
    struct Queue;
}

namespace Tasks
{
    // Tasks still to finish whose completions go to the queue: running, or waiting on a platform
    // timer. Periodic tasks don't count. A delayed task on a queue with virtual time counts once
    // it is due; until then Internal::Waiting counts it.
    u32 InFlight(EventQueue::Queue* queue);

    void Initialize(SArena* permanentArena);
    void BeginShutdown();
    void Shutdown();
}

namespace Tasks::Internal
{
    // Starts the queue's delayed and periodic tasks that are due on its virtual clock. Each frame.
    void Advance(EventQueue::Queue* queue);
    // The queue's delayed tasks waiting on its virtual clock, and when the next of its delayed or
    // periodic tasks is due.
    u32 Waiting(EventQueue::Queue* queue, u64* nextDueUs);
    void ReleaseQueue(EventQueue::Queue* queue);
}

// What each platform's backend provides. tasks.cpp builds the public API on it, and keeps the
// timers of a queue on virtual time (the harness's) itself, firing them as plain tasks when due.
namespace Tasks::Backend
{
    // Fires after delayMs, then every periodMs when that isn't 0.
    Handle Submit(Fn work, CompletionFn done, void* context, u32 delayMs, u32 periodMs);
    void Cancel(Handle h);
    u32 InFlight(EventQueue::Queue* queue);
    void ReleaseQueue(EventQueue::Queue* queue);
}
