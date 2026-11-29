#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/platform/input/drop.h"
#include "loopui/platform/input/input.h"

struct SArena;

namespace Runtime::EventQueue
{
    enum class EventKind : u8
    {
        PointerMove = 0,
        PointerButton,
        Scroll,
        Key,
        Text,
        InputReset,
        Call,
        // A drag from another app entering, moving over or leaving the window, and its drop.
        DropEnter,
        DropMove,
        DropLeave,
        Drop,
    };

    struct Event
    {
        u64 TimestampUs = 0;
        EventKind Kind = EventKind::PointerMove;
        u16 Modifiers = 0;
        u16 ConsumedModifiers = 0;
        Input::Key Key = {};
        Input::KeyPhase KeyPhase = Input::KeyPhase::Press;
        u8 IsText : 1 = false;
        Input::PointerButton PointerButton = Input::PointerButton::None;
        Point32 PointerPosition = {};
        bool PointerDown = false;
        Input::ScrollDelta Scroll = {};
        u32 CodePoint = 0;
        void (*Fn)(void* data) = nullptr;
        void* Data = nullptr;
        Input::DropSummary DropSummary = {};
        Input::DropPayload* DropPayload = nullptr;
    };

    struct Queue;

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

    Queue* Current();

    // The queue's clock, in microseconds.
    u64 Now(Queue* queue);
    bool HasVirtualTime(Queue* queue);

    // Any thread. The queue grows while the context's thread is busy; this returns false only
    // when 65536 events are already waiting, as when that thread has stopped running frames. A
    // drop's payload stays the caller's when this returns false.
    bool Post(Queue* queue, const Event& event);

    // Any thread. Past that limit, input is dropped with a warning in the log, and a Call fails:
    // work handed back from another thread can't be dropped.
    void PostPointerMove(Queue* queue, i32 x, i32 y);
    void PostPointerButton(Queue* queue, Input::PointerButton button, bool isDown, u16 modifiers);
    void PostScroll(Queue* queue, const Input::ScrollDelta& delta, u16 modifiers);
    void PostKey(Queue* queue, Input::Key key, Input::KeyPhase phase, u16 modifiers, u16 consumedModifiers = 0);
    void PostText(Queue* queue, u32 codePoint);
    void PostInputReset(Queue* queue);

    // Any thread. A drag from another app, at a point in the window's pixels as the pointer's are.
    // Returns false only when 65536 events are already waiting and the event was dropped.
    bool PostDropEnter(Queue* queue, i32 x, i32 y, const Input::DropSummary& summary);
    bool PostDropMove(Queue* queue, i32 x, i32 y);
    bool PostDropLeave(Queue* queue);
    // Any thread. The queue takes the payload (Input::Internal::Drop::Create): whoever pops the event
    // releases it, and so does the queue, at once when it is full and when it is destroyed with the
    // event still in it.
    bool PostDrop(Queue* queue, i32 x, i32 y, Input::DropPayload* payload);

    // Runs fn(data) on the context's thread during its next frame.
    void Call(Queue* queue, void (*fn)(void* data), void* data);

    bool Pop(Queue* queue, Event* outEvent);
    bool IsEmpty(Queue* queue);
}
