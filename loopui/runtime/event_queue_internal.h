#pragma once
#include "loopui/runtime/event_queue.h"
#include "loopui/platform/input/sink_internal.h"

struct SArena;

namespace EventQueue
{
    struct Event
    {
        Input::Event Input = {};
        void (*Fn)(void* data) = nullptr;
        void* Data = nullptr;
        bool Automated = false;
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

    bool HasVirtualTime(Queue* queue);

    void OpenCalls(Queue* queue);
    void CloseCalls(Queue* queue);
    bool IsClosing(Queue* queue);

    void Wake(Queue* queue);

    // Any thread. The queue grows while the context's thread is busy; this returns false only
    // when 65536 events are already waiting, as when that thread has stopped running frames.
    bool Post(Queue* queue, const Input::Event& event, bool automated = false);

    Dispatch::Target Target(Queue* queue);
    // The sink takes ownership of drop payloads even when a stalled queue rejects input.
    Input::Sink Sink(Queue* queue);

    bool Pop(Queue* queue, Event* outEvent);
    u32 PendingCount(Queue* queue);
    inline bool IsEmpty(Queue* queue) { return PendingCount(queue) == 0; }
}
