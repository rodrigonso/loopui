#include "loopui/pch_platform.h"
#include "loopui/core/time.h"
#include "loopui/core/utils.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/runtime/event_queue_internal.h"

namespace EventQueue
{
    struct Queue
    {
        u32 Head = 0;
        u32 Tail = 0;
        u32 Capacity = 0;
        Event* Events = nullptr;
        SArena* Storage = nullptr;
        bool DroppedInput = false;
        SLock Lock = {};
        QueueDesc Desc = {};
    };

    namespace
    {
        constexpr u32 c_initialCapacity = 256;
        constexpr u32 c_maxCapacity = 65536;
        Queue* g_current = nullptr;

        u32 Advance(const Queue* queue, u32 index) { return (index + 1) % queue->Capacity; }

        u32 Count(const Queue* queue) { return (queue->Tail + queue->Capacity - queue->Head) % queue->Capacity; }

        bool Grow(Queue* queue)
        {
            if (queue->Capacity >= c_maxCapacity) return false;
            const u32 capacity = queue->Capacity * 2;
            Event* events = SArena_PushArrayRaw<Event>(queue->Storage, capacity);
            const u32 count = Count(queue);
            for (u32 i = 0; i < count; i++) events[i] = queue->Events[(queue->Head + i) % queue->Capacity];
            queue->Events = events;
            queue->Capacity = capacity;
            queue->Head = 0;
            queue->Tail = count;
            return true;
        }

        bool Enqueue(Queue* queue, const Event& event, bool wake = true)
        {
            Event stamped = event;
            stamped.Input.TimestampUs = Now(queue);

            SLockAcquire(&queue->Lock);
            bool posted = true;
            const u32 last = (queue->Tail + queue->Capacity - 1) % queue->Capacity;
            if (stamped.Input.Kind == Input::EventKind::MouseMove && Count(queue) >= queue->Capacity / 2
                && stamped.Automated == queue->Events[last].Automated && queue->Events[last].Input.Kind == Input::EventKind::MouseMove)
            {
                queue->Events[last] = stamped;
            }
            else if (Advance(queue, queue->Tail) != queue->Head || Grow(queue))
            {
                queue->Events[queue->Tail] = stamped;
                queue->Tail = Advance(queue, queue->Tail);
            }
            else
            {
                posted = false;
            }
            SLockRelease(&queue->Lock);

            if (posted && wake && queue->Desc.Wake) queue->Desc.Wake(queue->Desc.User);
            return posted;
        }

        bool Produce(Queue* queue, const Event& event, bool wake = true)
        {
            if (Enqueue(queue, event, wake)) return true;
            Input::Internal::Drop::Release(event.Input.DropPayload);
            S_FAIL_IF(event.Fn,
                S("65536 events are waiting for the context's thread, which has stopped running frames. Work handed back from "
                  "another thread can't be dropped. Look for a frame that never returns: a wait, a lock or a blocking call in "
                  "Build."));
            SLockAcquire(&queue->Lock);
            const bool first = !queue->DroppedInput;
            queue->DroppedInput = true;
            SLockRelease(&queue->Lock);
            if (first) Log::Warn(S("Input: the context's thread has stopped running frames; dropping input until it catches up"));
            return false;
        }

        u64 DefaultClock(void*) { return Time::GetTickCountUs(); }
    }

    Queue* Create(SArena* arena, void (*wake)(void* user), void* user)
    {
        return Create(arena, { .User = user, .Clock = DefaultClock, .Wake = wake });
    }

    Queue* Create(SArena* arena, const QueueDesc& desc)
    {
        S_FAIL_IF(!desc.Clock, S("An event queue needs a clock"));
        Queue* queue = SArena_Push<Queue>(arena);
        // Doubling to the largest capacity uses less than twice its size.
        queue->Storage = SArena_Create({ .Name = "event queue", .Reserve = 2 * sizeof(Event) * c_maxCapacity });
        queue->Capacity = c_initialCapacity;
        queue->Events = SArena_PushArrayRaw<Event>(queue->Storage, queue->Capacity);
        queue->Desc = desc;
        return queue;
    }

    void Destroy(Queue* queue)
    {
        if (!queue) return;
        if (g_current == queue) g_current = nullptr;
        for (u32 i = queue->Head; i != queue->Tail; i = Advance(queue, i)) Input::Internal::Drop::Release(queue->Events[i].Input.DropPayload);
        SArena_Release(queue->Storage);
        *queue = {};
    }

    void Bind(Queue* queue) { g_current = queue; }

    Queue* Current() { return g_current; }

    u64 Now(Queue* queue) { return queue->Desc.Clock(queue->Desc.User); }

    bool HasVirtualTime(Queue* queue) { return queue->Desc.VirtualTime; }

    bool Post(Queue* queue, const Input::Event& event, bool automated)
    {
        return Enqueue(queue, { .Input = event, .Automated = automated });
    }

    bool Pop(Queue* queue, Event* outEvent)
    {
        SLockAcquire(&queue->Lock);
        const bool queued = queue->Head != queue->Tail;
        if (queued)
        {
            *outEvent = queue->Events[queue->Head];
            queue->Head = Advance(queue, queue->Head);
        }
        else
        {
            queue->DroppedInput = false;
        }
        SLockRelease(&queue->Lock);
        return queued;
    }

    bool IsEmpty(Queue* queue)
    {
        SLockAcquire(&queue->Lock);
        const bool empty = queue->Head == queue->Tail;
        SLockRelease(&queue->Lock);
        return empty;
    }

    void Wake(Queue* queue)
    {
        if (queue && queue->Desc.Wake) queue->Desc.Wake(queue->Desc.User);
    }

    Dispatch::Target Target(Queue* queue)
    {
        if (!queue) return {};
        return { queue,
            [](void* user, void (*fn)(void*), void* data) { Call(static_cast<Queue*>(user), fn, data); },
            [](void* user) { Wake(static_cast<Queue*>(user)); } };
    }

    Input::Sink Sink(Queue* queue)
    {
        S_FAIL_IF(!queue);
        return { Target(queue), [](void* user, const Input::Event& input, bool wake)
        {
            return Produce(static_cast<Queue*>(user), { .Input = input }, wake);
        } };
    }

    void Call(Queue* queue, void (*fn)(void* data), void* data)
    {
        S_FAIL_IF(!queue || !fn, S("EventQueue::Call needs a queue and a callback"));
        Produce(queue, { .Fn = fn, .Data = data });
    }

    u32 DrainCalls(Queue* queue)
    {
        if (!queue) return 0;
        u32 count = 0;
        Event evt;
        while (Pop(queue, &evt))
        {
            if (evt.Fn)
            {
                evt.Fn(evt.Data);
                count++;
            }
            else
            {
                Input::Internal::Drop::Release(evt.Input.DropPayload);
            }
        }
        return count;
    }
}
