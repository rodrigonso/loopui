#pragma once
#include "loopui/platform/event_queue/event_queue.h"
#include "loopui/platform/input/drop.h"
#include "loopui/platform/input/input.h"

struct SArena;

namespace EventQueue
{
    struct Event
    {
        Input::Event Input = {};
        void (*Fn)(void* data) = nullptr;
        void* Data = nullptr;
        bool IsCall = false;
    };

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

    void Bind(Queue* queue);
    bool HasVirtualTime(Queue* queue);

    void Wake(Queue* queue);
    void BeginBatch(Queue* queue);
    void EndBatch(Queue* queue);

    struct BatchScope
    {
        Queue* QueuePtr = nullptr;
        explicit BatchScope(Queue* queue) : QueuePtr(queue) { BeginBatch(QueuePtr); }
        ~BatchScope() { EndBatch(QueuePtr); }
        BatchScope(const BatchScope&) = delete;
        BatchScope& operator=(const BatchScope&) = delete;
    };

    u32 NextKeyEventId(Queue* queue);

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
    u32 PostKey(Queue* queue, Input::Key key, Input::KeyPhase phase, u16 modifiers);
    void PostText(Queue* queue, u32 codePoint, u16 modifiers = 0, u32 keyEventId = 0);
    void PostInputReset(Queue* queue);

    bool PostDropEnter(Queue* queue, i32 x, i32 y, const Input::DropSummary& summary);
    bool PostDropMove(Queue* queue, i32 x, i32 y);
    bool PostDropLeave(Queue* queue);
    bool PostDrop(Queue* queue, i32 x, i32 y, Input::DropPayload* payload);

    bool Pop(Queue* queue, Event* outEvent);
    bool IsEmpty(Queue* queue);
    void Clear(Queue* queue);
    void* FindCallInRange(Queue* queue, const void* base, u64 size);
}
