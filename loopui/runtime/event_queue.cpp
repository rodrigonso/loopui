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
        Event* Events = nullptr;
        SLock Lock = {};
        QueueDesc Desc = {};
    };

    namespace
    {
        constexpr u32 c_capacity = 256;

        constexpr u32 Advance(u32 index) { return (index + 1) % c_capacity; }

        Event MakeEvent(EventKind kind)
        {
            Event event = {};
            event.Kind = kind;
            return event;
        }

        void Produce(Queue* queue, const Event& event)
        {
            if (!Post(queue, event)) S_FAIL(S("Event queue overflow"));
        }

        void PostKind(Queue* queue, EventKind kind) { Produce(queue, MakeEvent(kind)); }
    } // namespace

    Queue* Create(SArena* arena, const QueueDesc& desc)
    {
        S_FAIL_IF(!desc.Clock, S("An event queue needs a clock"));
        Queue* queue = SArena_PushAndZeroStruct(arena, Queue);
        queue->Events = (Event*)SArena_Alloc(arena, sizeof(Event) * c_capacity, alignof(Event));
        queue->Desc = desc;
        return queue;
    }

    bool Post(Queue* queue, const Event& event)
    {
        Event stamped = event;
        stamped.TimestampUs = queue->Desc.Clock(queue->Desc.User);

        SLockAcquire(&queue->Lock);
        const bool full = Advance(queue->Tail) == queue->Head;
        if (!full)
        {
            queue->Events[queue->Tail] = stamped;
            queue->Tail = Advance(queue->Tail);
        }
        SLockRelease(&queue->Lock);

        if (!full && queue->Desc.Wake) queue->Desc.Wake(queue->Desc.User);
        return !full;
    }

    bool Pop(Queue* queue, Event* outEvent)
    {
        SLockAcquire(&queue->Lock);
        const bool queued = queue->Head != queue->Tail;
        if (queued)
        {
            *outEvent = queue->Events[queue->Head];
            queue->Head = Advance(queue->Head);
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
