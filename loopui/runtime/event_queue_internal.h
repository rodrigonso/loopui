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
        bool VirtualTime = false;
    };

    Queue* Create(SArena* arena, const QueueDesc& desc);

    bool HasVirtualTime(Queue* queue);

    void OpenCalls(Queue* queue);
    void CloseCalls(Queue* queue);
    bool IsClosing(Queue* queue);

    void Wake(Queue* queue);

    bool Post(Queue* queue, const Input::Event& event, bool automated = false);

    Dispatch::Target Target(Queue* queue);
    Input::Sink Sink(Queue* queue);

    bool Pop(Queue* queue, Event* outEvent);
    u32 PendingCount(Queue* queue);
    inline bool IsEmpty(Queue* queue) { return PendingCount(queue) == 0; }
}
