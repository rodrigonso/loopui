#pragma once
#include "loopui/runtime/tasks.h"

struct SArena;

namespace EventQueue
{
    struct Queue;
}

namespace Tasks
{
    void Initialize(SArena* permanentArena);
    void BeginShutdown();
    void Shutdown();
}

namespace Tasks::Internal
{
    constexpr u32 c_maxNamed = 64;

    struct Activity
    {
        u32 InFlight = 0;            // Dispatched tasks, excluding native periodic timers.
        u32 Waiting = 0;             // One-shot timers waiting on the virtual clock.
        u64 NextDueUs = UINT64_MAX;  // Earliest virtual deadline, including periodic timers.
        u32 NamedCount = 0;          // Work between Tasks::Begin and End.
        const SChar* Named[c_maxNamed] = {};
    };

    Activity Snapshot(EventQueue::Queue* queue);
    // Starts the queue's delayed and periodic tasks that are due on its virtual clock. Each frame.
    void Advance(EventQueue::Queue* queue);
    void CancelQueue(EventQueue::Queue* queue);
    void Drain(EventQueue::Queue* queue);
}
