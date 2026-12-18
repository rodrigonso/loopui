#pragma once
#include "loopui/runtime/tasks.h"

struct SArena;

namespace EventQueue
{
    struct Queue;
}

namespace Tasks
{
    // Tasks still to finish whose completions go to the queue: running, or waiting on a platform
    // timer. Native periodic timers don't count. Virtual timers count only while dispatched;
    // until then Internal::Waiting reports their deadlines.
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
