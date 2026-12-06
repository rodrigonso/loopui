#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/platform/input/drop.h"
#include "loopui/platform/input/input.h"

namespace EventQueue
{
    struct Queue;

    Queue* Current();

    // The queue's clock, in microseconds.
    u64 Now(Queue* queue);

    // Any thread. The queue grows while the context's thread is busy; this returns false only
    // when 65536 events are already waiting, as when that thread has stopped running frames.
    bool Post(Queue* queue, const Input::Event& event);

    // Any thread. Past that limit, input is dropped with a warning in the log, and a Call fails:
    // work handed back from another thread can't be dropped.
    void PostPointerMove(Queue* queue, i32 x, i32 y);
    void PostPointerButton(Queue* queue, Input::PointerButton button, bool isDown, u16 modifiers);
    void PostScroll(Queue* queue, const Input::ScrollDelta& delta, u16 modifiers);
    void PostMagnify(Queue* queue, const Input::MagnifyDelta& delta, u16 modifiers);
    void PostTouch(Queue* queue, Input::EventKind kind, u32 touchId, i32 x, i32 y, u16 modifiers);
    void PostKey(Queue* queue, Input::Key key, Input::KeyPhase phase, u16 modifiers);
    void PostText(Queue* queue, u32 codePoint);
    void PostInputReset(Queue* queue);

    bool PostDropEnter(Queue* queue, i32 x, i32 y, const Input::DropSummary& summary);
    bool PostDropMove(Queue* queue, i32 x, i32 y);
    bool PostDropLeave(Queue* queue);
    bool PostDrop(Queue* queue, i32 x, i32 y, Input::DropPayload* payload);

    // Runs fn(data) on the context's thread during its next frame.
    void Call(Queue* queue, void (*fn)(void* data), void* data);
}
