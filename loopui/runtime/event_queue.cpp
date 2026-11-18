#include "loopui/pch.h"
#include "loopui/core/utils.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/runtime/event_queue.h"

namespace Runtime::EventQueue
{
    struct Queue
    {
        u32 Head = 0;
        u32 Tail = 0;
        u32 Capacity = 0;
        Event* Events = nullptr;
        SArena* Arena = nullptr;
        bool DroppedInput = false;
        SLock Lock = {};
        QueueDesc Desc = {};
    };

    namespace
    {
        // Events wait here while the context's thread is busy, so a slow frame (a blocking call in
        // Build, a modal dialog) only makes the queue longer. It starts small and doubles as
        // needed, and once it is half full, a pointer move replaces the move queued just before
        // it, since only where the pointer ended up matters by then.
        constexpr u32 c_initialCapacity = 256;
        // A queue this long means the context's thread has stopped running frames. Input past it
        // is dropped; work handed back from other threads still fails, since dropping it would
        // leave whoever waits for it waiting for good.
        constexpr u32 c_maxCapacity = 65536;

        u32 Advance(const Queue* queue, u32 index) { return (index + 1) % queue->Capacity; }

        u32 Count(const Queue* queue) { return (queue->Tail + queue->Capacity - queue->Head) % queue->Capacity; }

        // Under the lock. Doubles the ring, keeping the queued events in order.
        bool Grow(Queue* queue)
        {
            if (queue->Capacity >= c_maxCapacity) return false;
            const u32 capacity = queue->Capacity * 2;
            Event* events = (Event*)SArena_Alloc(queue->Arena, sizeof(Event) * capacity, alignof(Event));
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

        void Produce(Queue* queue, const Event& event)
        {
            if (Post(queue, event)) return;
            S_FAIL_IF(event.Kind == EventKind::Call,
                S("65536 events are waiting for the context's thread, which has stopped running frames. Work handed back from "
                  "another thread can't be dropped. Look for a frame that never returns: a wait, a lock or a blocking call in "
                  "Build."));
            // Said once each time the queue fills, until the context's thread empties it.
            SLockAcquire(&queue->Lock);
            const bool first = !queue->DroppedInput;
            queue->DroppedInput = true;
            SLockRelease(&queue->Lock);
            if (first) Log::Warn(S("Input: the context's thread has stopped running frames; dropping input until it catches up"));
        }

        void PostKind(Queue* queue, EventKind kind) { Produce(queue, MakeEvent(kind)); }
    } // namespace

    Queue* Create(SArena* arena, const QueueDesc& desc)
    {
        S_FAIL_IF(!desc.Clock, S("An event queue needs a clock"));
        Queue* queue = SArena_PushAndZeroStruct(arena, Queue);
        queue->Capacity = c_initialCapacity;
        queue->Events = (Event*)SArena_Alloc(arena, sizeof(Event) * queue->Capacity, alignof(Event));
        queue->Arena = arena;
        queue->Desc = desc;
        return queue;
    }

    bool Post(Queue* queue, const Event& event)
    {
        Event stamped = event;
        stamped.TimestampUs = queue->Desc.Clock(queue->Desc.User);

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

    void Call(Queue* queue, void (*fn)(void* data), void* data)
    {
        Event evt = MakeEvent(EventKind::Call);
        evt.Fn = fn;
        evt.Data = data;
        Produce(queue, evt);
    }
}
