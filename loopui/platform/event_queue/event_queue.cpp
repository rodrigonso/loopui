#include "loopui/pch.h"
#include "loopui/core/time.h"
#include "loopui/core/utils.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"

namespace EventQueue
{
    struct Queue
    {
        u32 Head = 0;
        u32 CommittedTail = 0;
        u32 Tail = 0;
        u32 Capacity = 0;
        u32 BatchDepth = 0;
        u32 NextKeyId = 0;
        Event* Events = nullptr;
        SArena* Storage = nullptr;
        bool DroppedInput = false;
        bool BatchPendingWake = false;
        SLock Lock = {};
        QueueDesc Desc = {};
    };

    namespace
    {
        constexpr u32 c_initialCapacity = 256;
        constexpr u32 c_maxCapacity = 65536;
        Queue* g_current = nullptr;

        u32 Advance(const Queue* queue, u32 index) { return (index + 1) % queue->Capacity; }

        u32 Distance(const Queue* queue, u32 from, u32 to) { return (to + queue->Capacity - from) % queue->Capacity; }

        u32 Count(const Queue* queue) { return Distance(queue, queue->Head, queue->Tail); }

        bool Grow(Queue* queue)
        {
            if (queue->Capacity >= c_maxCapacity) return false;
            const u32 capacity = queue->Capacity * 2;
            Event* events = SArena_PushArrayRaw<Event>(queue->Storage, capacity);
            const u32 committedCount = Distance(queue, queue->Head, queue->CommittedTail);
            const u32 count = Count(queue);
            for (u32 i = 0; i < count; i++) events[i] = queue->Events[(queue->Head + i) % queue->Capacity];
            queue->Events = events;
            queue->Capacity = capacity;
            queue->Head = 0;
            queue->CommittedTail = committedCount;
            queue->Tail = count;
            return true;
        }

        bool Enqueue(Queue* queue, const Event& event)
        {
            Event stamped = event;
            stamped.Input.TimestampUs = Now(queue);

            SLockAcquire(&queue->Lock);
            bool posted = true;
            bool shouldWake = false;
            const u32 last = (queue->Tail + queue->Capacity - 1) % queue->Capacity;
            const bool canCoalesce = queue->BatchDepth == 0 || queue->Tail != queue->CommittedTail;
            if (canCoalesce && !stamped.IsCall && stamped.Input.Kind == Input::EventKind::MouseMove && Count(queue) >= queue->Capacity / 2
                && !queue->Events[last].IsCall && queue->Events[last].Input.Kind == Input::EventKind::MouseMove)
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
            if (posted)
            {
                if (queue->BatchDepth == 0)
                {
                    queue->CommittedTail = queue->Tail;
                    shouldWake = true;
                }
                else
                {
                    queue->BatchPendingWake = true;
                }
            }
            SLockRelease(&queue->Lock);

            if (shouldWake && queue->Desc.Wake) queue->Desc.Wake(queue->Desc.User);
            return posted;
        }

        bool Produce(Queue* queue, const Event& event)
        {
            if (Enqueue(queue, event)) return true;
            Input::Internal::Drop::Release(event.Input.DropPayload);
            S_FAIL_IF(event.IsCall,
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

        bool ProduceInput(Queue* queue, const Input::Event& input) { return Produce(queue, { .Input = input }); }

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

    bool Post(Queue* queue, const Input::Event& event) { return Enqueue(queue, { .Input = event }); }

    bool Pop(Queue* queue, Event* outEvent)
    {
        SLockAcquire(&queue->Lock);
        const bool queued = queue->Head != queue->CommittedTail;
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
        const bool empty = queue->Head == queue->CommittedTail;
        SLockRelease(&queue->Lock);
        return empty;
    }

    void Wake(Queue* queue)
    {
        if (queue && queue->Desc.Wake) queue->Desc.Wake(queue->Desc.User);
    }

    void BeginBatch(Queue* queue)
    {
        if (!queue) return;
        SLockAcquire(&queue->Lock);
        ++queue->BatchDepth;
        SLockRelease(&queue->Lock);
    }

    void EndBatch(Queue* queue)
    {
        if (!queue) return;
        SLockAcquire(&queue->Lock);
        S_FAIL_IF(queue->BatchDepth == 0, S("EventQueue::EndBatch without matching BeginBatch"));
        bool shouldWake = false;
        if (--queue->BatchDepth == 0)
        {
            queue->CommittedTail = queue->Tail;
            shouldWake = queue->BatchPendingWake;
            queue->BatchPendingWake = false;
        }
        SLockRelease(&queue->Lock);
        if (shouldWake && queue->Desc.Wake) queue->Desc.Wake(queue->Desc.User);
    }

    u32 NextKeyEventId(Queue* queue)
    {
        if (!queue) return 0;
        SLockAcquire(&queue->Lock);
        if (++queue->NextKeyId == 0) ++queue->NextKeyId;
        const u32 id = queue->NextKeyId;
        SLockRelease(&queue->Lock);
        return id;
    }

    void Clear(Queue* queue)
    {
        if (!queue) return;
        SLockAcquire(&queue->Lock);
        for (u32 i = queue->Head; i != queue->Tail; i = Advance(queue, i)) Input::Internal::Drop::Release(queue->Events[i].Input.DropPayload);
        queue->Head = 0;
        queue->CommittedTail = 0;
        queue->Tail = 0;
        queue->DroppedInput = false;
        queue->BatchPendingWake = false;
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
            if (!evt.IsCall || !evt.Fn) continue;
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
        ProduceInput(queue, { .Kind = Input::EventKind::MouseMove, .Position = { x, y } });
    }

    void PostPointerButton(Queue* queue, Input::PointerButton button, bool isDown, u16 modifiers)
    {
        ProduceInput(queue, {
            .Kind = isDown ? Input::EventKind::PointerDown : Input::EventKind::PointerUp,
            .Modifiers = modifiers,
            .PointerButton = button,
        });
    }

    void PostScroll(Queue* queue, const Input::ScrollDelta& delta, u16 modifiers)
    {
        ProduceInput(queue, {
            .Kind = Input::EventKind::Scroll,
            .Modifiers = modifiers,
            .ScrollDeltaX = delta.X,
            .ScrollDeltaY = delta.Y,
            .ScrollUnit = delta.Unit,
            .GesturePhase = delta.Phase,
        });
    }

    void PostMagnify(Queue* queue, const Input::MagnifyDelta& delta, u16 modifiers)
    {
        ProduceInput(queue, {
            .Kind = Input::EventKind::Magnify,
            .Modifiers = modifiers,
            .GesturePhase = delta.Phase,
            .MagnifyDelta = delta.Delta,
        });
    }

    void PostTouch(Queue* queue, Input::EventKind kind, u32 touchId, i32 x, i32 y, u16 modifiers)
    {
        ProduceInput(queue, {
            .Kind = kind,
            .Modifiers = modifiers,
            .Position = { x, y },
            .TouchId = touchId,
        });
    }

    u32 PostKey(Queue* queue, Input::Key key, Input::KeyPhase phase, u16 modifiers)
    {
        const u32 id = phase != Input::KeyPhase::Release ? NextKeyEventId(queue) : 0;
        const bool posted = ProduceInput(queue, {
            .Kind = Input::EventKind::Key,
            .Modifiers = modifiers,
            .Key = key,
            .IsText = phase != Input::KeyPhase::Release && Input::IsTextKey(key, modifiers),
            .KeyPhase = phase,
            .KeyEventId = id,
        });
        return posted ? id : 0;
    }

    void PostText(Queue* queue, u32 codePoint, u16 modifiers, u32 keyEventId)
    {
        if (!Input::IsPrintableText(codePoint, modifiers)) return;
        ProduceInput(queue, {
            .Kind = Input::EventKind::Text,
            .Modifiers = modifiers,
            .CodePoint = codePoint,
            .KeyEventId = keyEventId,
        });
    }

    void PostInputReset(Queue* queue) { ProduceInput(queue, { .Kind = Input::EventKind::InputReset }); }

    bool PostDropEnter(Queue* queue, i32 x, i32 y, const Input::DropSummary& summary)
    {
        return ProduceInput(queue, {
            .Kind = Input::EventKind::DropEnter,
            .Position = { x, y },
            .DropSummary = summary,
        });
    }

    bool PostDropMove(Queue* queue, i32 x, i32 y)
    {
        return ProduceInput(queue, { .Kind = Input::EventKind::DropMove, .Position = { x, y } });
    }

    bool PostDropLeave(Queue* queue) { return ProduceInput(queue, { .Kind = Input::EventKind::DropLeave }); }

    bool PostDrop(Queue* queue, i32 x, i32 y, Input::DropPayload* payload)
    {
        return ProduceInput(queue, {
            .Kind = Input::EventKind::Drop,
            .Position = { x, y },
            .DropSummary = Input::Internal::Drop::Summarize(payload),
            .DropPayload = payload,
        });
    }

    void Call(Queue* queue, void (*fn)(void* data), void* data)
    {
        Produce(queue, { .Fn = fn, .Data = data, .IsCall = true });
    }

    u32 DrainCalls(Queue* queue)
    {
        if (!queue) return 0;
        u32 count = 0;
        Event evt;
        while (Pop(queue, &evt))
        {
            if (evt.IsCall)
            {
                if (evt.Fn) evt.Fn(evt.Data);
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
