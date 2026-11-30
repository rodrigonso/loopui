#include "loopui/pch.h"
#include "loopui/core/utils.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/runtime/event_queue.h"

namespace Runtime::EventQueue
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

        u32 Advance(const Queue* queue, u32 index) { return (index + 1) % queue->Capacity; }

        u32 Count(const Queue* queue) { return (queue->Tail + queue->Capacity - queue->Head) % queue->Capacity; }

        bool Grow(Queue* queue)
        {
            if (queue->Capacity >= c_maxCapacity) return false;
            const u32 capacity = queue->Capacity * 2;
            Event* events = SArena_PushArrayNoZero<Event>(queue->Storage, capacity);
            const u32 count = Count(queue);
            for (u32 i = 0; i < count; i++) events[i] = queue->Events[(queue->Head + i) % queue->Capacity];
            queue->Events = events;
            queue->Capacity = capacity;
            queue->Head = 0;
            queue->Tail = count;
            return true;
        }

        Event MakeEvent(EventKind kind)
        {
            Event event = {};
            event.Kind = kind;
            return event;
        }

        bool Produce(Queue* queue, const Event& event)
        {
            if (Post(queue, event)) return true;
            Input::Internal::Drop::Release(event.DropPayload);
            S_FAIL_IF(event.Kind == EventKind::Call,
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

        bool PostKind(Queue* queue, EventKind kind) { return Produce(queue, MakeEvent(kind)); }
    }

    Queue* Create(SArena* arena, const QueueDesc& desc)
    {
        S_FAIL_IF(!desc.Clock, S("An event queue needs a clock"));
        Queue* queue = SArena_PushAndZeroStruct(arena, Queue);
        // Doubling to the largest capacity uses less than twice its size.
        queue->Storage = SArena_Create({ .Name = "event queue", .Reserve = 2 * sizeof(Event) * c_maxCapacity });
        queue->Capacity = c_initialCapacity;
        queue->Events = SArena_PushArrayNoZero<Event>(queue->Storage, queue->Capacity);
        queue->Desc = desc;
        return queue;
    }

    void Destroy(Queue* queue)
    {
        if (!queue) return;
        for (u32 i = queue->Head; i != queue->Tail; i = Advance(queue, i)) Input::Internal::Drop::Release(queue->Events[i].DropPayload);
        SArena_Release(queue->Storage);
        *queue = {};
    }

    u64 Now(Queue* queue) { return queue->Desc.Clock(queue->Desc.User); }

    bool HasVirtualTime(Queue* queue) { return queue->Desc.VirtualTime; }

    bool Post(Queue* queue, const Event& event)
    {
        Event stamped = event;
        stamped.TimestampUs = Now(queue);

        SLockAcquire(&queue->Lock);
        bool posted = true;
        const u32 last = (queue->Tail + queue->Capacity - 1) % queue->Capacity;
        if (stamped.Kind == EventKind::PointerMove && Count(queue) >= queue->Capacity / 2 && queue->Events[last].Kind == EventKind::PointerMove)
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

        if (posted && queue->Desc.Wake) queue->Desc.Wake(queue->Desc.User);
        return posted;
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

    void Clear(Queue* queue)
    {
        if (!queue) return;
        SLockAcquire(&queue->Lock);
        for (u32 i = queue->Head; i != queue->Tail; i = Advance(queue, i)) Input::Internal::Drop::Release(queue->Events[i].DropPayload);
        queue->Head = 0;
        queue->Tail = 0;
        queue->DroppedInput = false;
        SLockRelease(&queue->Lock);
    }

    void* FindCallInRange(Queue* queue, const void* base, u64 size)
    {
        if (!queue || !base || !size) return nullptr;
        const u64 start = (u64)(uintptr_t)base;
        void* match = nullptr;
        SLockAcquire(&queue->Lock);
        for (u32 i = queue->Head; i != queue->Tail; i = Advance(queue, i))
        {
            const Event& evt = queue->Events[i];
            if (evt.Kind != EventKind::Call || !evt.Fn) continue;
            const u64 addr = (u64)(uintptr_t)evt.Fn;
            if (addr >= start && addr - start < size)
            {
                match = (void*)evt.Fn;
                break;
            }
        }
        SLockRelease(&queue->Lock);
        return match;
    }

    void PostPointerMove(Queue* queue, i32 x, i32 y)
    {
        Event evt = MakeEvent(EventKind::PointerMove);
        evt.PointerPosition = { x, y };
        Produce(queue, evt);
    }

    void PostPointerButton(Queue* queue, Input::PointerButton button, bool isDown, u16 modifiers)
    {
        Event evt = MakeEvent(EventKind::PointerButton);
        evt.Modifiers = modifiers;
        evt.PointerButton = button;
        evt.PointerDown = isDown;
        Produce(queue, evt);
    }

    void PostScroll(Queue* queue, const Input::ScrollDelta& delta, u16 modifiers)
    {
        Event evt = MakeEvent(EventKind::Scroll);
        evt.Modifiers = modifiers;
        evt.Scroll = delta;
        Produce(queue, evt);
    }

    void PostKey(Queue* queue, Input::Key key, Input::KeyPhase phase, u16 modifiers, u16 consumedModifiers)
    {
        Event evt = MakeEvent(EventKind::Key);
        evt.Modifiers = modifiers;
        evt.ConsumedModifiers = consumedModifiers;
        evt.Key = key;
        evt.KeyPhase = phase;
        if (phase != Input::KeyPhase::Release)
        {
            evt.IsText = Input::IsTextKey(key, modifiers, consumedModifiers);
        }
        Produce(queue, evt);
    }

    void PostText(Queue* queue, u32 codePoint)
    {
        if (!Input::IsUnicodeScalar(codePoint)) return;
        Event evt = MakeEvent(EventKind::Text);
        evt.CodePoint = codePoint;
        Produce(queue, evt);
    }

    void PostInputReset(Queue* queue) { PostKind(queue, EventKind::InputReset); }

    bool PostDropEnter(Queue* queue, i32 x, i32 y, const Input::DropSummary& summary)
    {
        Event evt = MakeEvent(EventKind::DropEnter);
        evt.PointerPosition = { x, y };
        evt.DropSummary = summary;
        return Produce(queue, evt);
    }

    bool PostDropMove(Queue* queue, i32 x, i32 y)
    {
        Event evt = MakeEvent(EventKind::DropMove);
        evt.PointerPosition = { x, y };
        return Produce(queue, evt);
    }

    bool PostDropLeave(Queue* queue) { return PostKind(queue, EventKind::DropLeave); }

    bool PostDrop(Queue* queue, i32 x, i32 y, Input::DropPayload* payload)
    {
        Event evt = MakeEvent(EventKind::Drop);
        evt.PointerPosition = { x, y };
        evt.DropSummary = Input::Internal::Drop::Summarize(payload);
        evt.DropPayload = payload;
        return Produce(queue, evt);
    }

    void Call(Queue* queue, void (*fn)(void* data), void* data)
    {
        Event evt = MakeEvent(EventKind::Call);
        evt.Fn = fn;
        evt.Data = data;
        Produce(queue, evt);
    }
}
