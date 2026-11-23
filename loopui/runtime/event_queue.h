#pragma once
#include "loopui/core/types/basictypes.h"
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
    };

    struct Queue;

    struct QueueDesc
    {
        void* User = nullptr;
        u64 (*Clock)(void* user) = nullptr;
        void (*Wake)(void* user) = nullptr;
    };

    // The queue takes its storage from an arena of its own, as it grows on whichever thread posts.
    // Destroy it once nothing posts to it any more.
    Queue* Create(SArena* arena, const QueueDesc& desc);
    void Destroy(Queue* queue);

    Queue* Current();

    // Any thread. The queue grows while the context's thread is busy; this returns false only
    // when 65536 events are already waiting, as when that thread has stopped running frames.
    bool Post(Queue* queue, const Event& event);

    // Any thread. Past that limit, input is dropped with a warning in the log, and a Call fails:
    // work handed back from another thread can't be dropped.
    void PostPointerMove(Queue* queue, i32 x, i32 y);
    void PostPointerButton(Queue* queue, Input::PointerButton button, bool isDown, u16 modifiers);
    void PostScroll(Queue* queue, const Input::ScrollDelta& delta, u16 modifiers);
    void PostKey(Queue* queue, Input::Key key, Input::KeyPhase phase, u16 modifiers, u16 consumedModifiers = 0);
    void PostText(Queue* queue, u32 codePoint);
    void PostInputReset(Queue* queue);

    // Runs fn(data) on the context's thread during its next frame.
    void Call(Queue* queue, void (*fn)(void* data), void* data);

    bool Pop(Queue* queue, Event* outEvent);
    bool IsEmpty(Queue* queue);
}
