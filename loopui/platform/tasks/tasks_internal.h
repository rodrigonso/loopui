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
    // Called by the platform backend when a scheduled slot fires on a pool thread.
    void Fire(u32 index, u32 generation);
}

// What each platform's backend provides. tasks.cpp owns the slot table, state machine,
// generation handles, completion delivery, periodic rearm, and virtual-time timers.
namespace Tasks::Backend
{
    void Initialize(SArena* permanentArena, u32 maxEntries);
    void Shutdown();

    // Schedules a single fire of (index, generation) after delayMs (0 = immediate pool work).
    // Returns an opaque retained handle, or nullptr on failure.
    void* Schedule(u32 index, u32 generation, u32 delayMs);
    void* Retain(void* native);
    void Release(void* native);
    void Disarm(void* native);
    void Wait(void* native);
}
