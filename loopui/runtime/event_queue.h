#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/platform/input/input.h"

struct SArena;

// The inbox of one context: input from its host, and work other threads hand back to it. A change
// to the host's environment is not an event: the host reads the environment before every frame,
// so it only asks for a frame, with a Call.
//
// The host that drives a context creates its queue, because the host decides what an event's
// timestamp means and how a post wakes it: a window host stamps with the wall clock and
// signals its render thread; an offscreen host stamps with its manual clock and wakes nothing,
// because nothing runs until it steps. The context drains the queue at the top of each frame.
namespace Runtime::EventQueue
{
    enum class EventKind : u8
    {
        PointerMove = 0,
        PointerButton,
        Scroll,
        Key,
        Text,
        // Input stopped arriving mid-gesture, as when the window lost focus: nothing is held down.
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
        Point32 PointerPosition = {}; // physical pixels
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
        u64 (*Clock)(void* user) = nullptr; // stamps each posted event
        void (*Wake)(void* user) = nullptr; // runs after each post, on the posting thread
    };

    Queue* Create(SArena* arena, const QueueDesc& desc);

    // The queue of the current context. Background work captures it when it is submitted, so
    // its completion returns to the context that asked for it.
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

    // The context's thread.
    bool Pop(Queue* queue, Event* outEvent);
    bool IsEmpty(Queue* queue);
}
