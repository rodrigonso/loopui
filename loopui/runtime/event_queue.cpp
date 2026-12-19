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
        u32 Count = 0;
        u32 Capacity = 0;
        Event* Events = nullptr;
        SArena* Storage = nullptr;
        bool DroppedInput = false;
        u32 Closing = 0;
        SLock Lock = {};
        QueueDesc Desc = {};

        Event& At(u32 offset) { return Events[(Head + offset) % Capacity]; }
    };

    namespace
    {
        constexpr u32 c_initialCapacity = 256;
        constexpr u32 c_maxCapacity = 65536;

        bool Grow(Queue* queue)
        {
            if (queue->Capacity == c_maxCapacity) return false;
            const size_t bytes = sizeof(Event) * queue->Capacity;
            S_FAIL_IF(!SArena_Extend(queue->Storage, queue->Events, bytes, 2 * bytes));
            // The ring is full. Only the prefix before Head wrapped around.
            memcpy(queue->Events + queue->Capacity, queue->Events, sizeof(Event) * queue->Head);
            queue->Capacity *= 2;
            return true;
        }

        bool Enqueue(Queue* queue, const Event& event, bool wake = true)
        {
            Event stamped = event;
            if (!event.Fn) stamped.Input.TimestampUs = Now(queue);

            SLockAcquire(&queue->Lock);
            if (stamped.Input.Kind == Input::EventKind::MouseMove && queue->Count >= queue->Capacity / 2)
            {
                const Event& last = queue->At(queue->Count - 1);
                if (last.Automated == stamped.Automated && last.Input.Kind == Input::EventKind::MouseMove) --queue->Count;
            }
            const bool posted = queue->Count < queue->Capacity || Grow(queue);
            if (posted) queue->At(queue->Count++) = stamped;
            SLockRelease(&queue->Lock);

            if (posted && wake) Wake(queue);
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
        queue->Storage = SArena_Create({ .Name = "event queue", .Reserve = sizeof(Event) * c_maxCapacity });
        queue->Capacity = c_initialCapacity;
        queue->Events = SArena_PushArrayRaw<Event>(queue->Storage, queue->Capacity);
        queue->Desc = desc;
        return queue;
    }

    void Destroy(Queue* queue)
    {
        if (!queue) return;
        S_FAIL_IF(Current() == queue, S("Unbind a context before destroying its queue"));
        for (u32 i = 0; i < queue->Count; ++i) Input::Internal::Drop::Release(queue->At(i).Input.DropPayload);
        SArena_Release(queue->Storage);
        *queue = {};
    }

    void OpenCalls(Queue* queue) { SAtomicStore(&queue->Closing, 0); }

    void CloseCalls(Queue* queue)
    {
        const bool closing = SAtomicExchange(&queue->Closing, 1) != 0;
        S_FAIL_IF(closing, S("The context is already shutting down"));
    }

    bool IsClosing(Queue* queue) { return queue && SAtomicLoad(&queue->Closing) != 0; }

    u64 Now(Queue* queue) { return queue->Desc.Clock(queue->Desc.User); }

    bool HasVirtualTime(Queue* queue) { return queue->Desc.VirtualTime; }

    bool Post(Queue* queue, const Input::Event& event, bool automated)
    {
        return Enqueue(queue, { .Input = event, .Automated = automated });
    }

    bool Pop(Queue* queue, Event* outEvent)
    {
        SLockAcquire(&queue->Lock);
        const bool queued = queue->Count != 0;
        if (queued)
        {
            *outEvent = queue->Events[queue->Head];
            queue->Head = (queue->Head + 1) % queue->Capacity;
            --queue->Count;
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
        const bool empty = queue->Count == 0;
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
        if (IsClosing(queue))
        {
            S_FAIL_IF(Current() == queue, S("EventQueue::Call cannot schedule work during shutdown"));
            return;
        }
        Produce(queue, { .Fn = fn, .Data = data });
    }

    u32 DrainCalls(Queue* queue)
    {
        if (!queue || IsClosing(queue)) return 0;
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
