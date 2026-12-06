#pragma once
#include "loopui/platform/event_queue/event_queue.h"

struct SArena;

namespace EventQueue
{
    struct Event
    {
        Input::Event Input = {};
        void (*Fn)(void* data) = nullptr;
        void* Data = nullptr;
        bool IsCall = false;
    };

    struct QueueDesc
    {
        void* User = nullptr;
        u64 (*Clock)(void* user) = nullptr;
        void (*Wake)(void* user) = nullptr;
        // The clock is virtual time that only moves as frames run, as under the harness, so
        // delayed and periodic tasks wait on it rather than on real time.
        bool VirtualTime = false;
    };

    // The queue takes its storage from an arena of its own, as it grows on whichever thread posts.
    // Destroy it once nothing posts to it any more.
    Queue* Create(SArena* arena, const QueueDesc& desc);
    void Destroy(Queue* queue);

    void Bind(Queue* queue);
    bool HasVirtualTime(Queue* queue);

    void Wake(Queue* queue);

    bool Pop(Queue* queue, Event* outEvent);
    bool IsEmpty(Queue* queue);
    void Clear(Queue* queue);
    void* FindCallInRange(Queue* queue, const void* base, u64 size);
}
