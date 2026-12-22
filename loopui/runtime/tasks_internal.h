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
        u32 InFlight = 0;
        u32 Waiting = 0;
        u64 NextDueUs = UINT64_MAX;
        u32 NamedCount = 0;
        const SChar* Named[c_maxNamed] = {};
    };

    Activity Snapshot(EventQueue::Queue* queue);
    void Advance(EventQueue::Queue* queue);
    void CancelQueue(EventQueue::Queue* queue);
    void Drain(EventQueue::Queue* queue);
}
