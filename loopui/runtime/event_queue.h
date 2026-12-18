#pragma once
#include "loopui/core/types/basictypes.h"

struct SArena;

namespace EventQueue
{
    struct Queue;

    Queue* Current();

    Queue* Create(SArena* arena, void (*wake)(void* user) = nullptr, void* user = nullptr);
    void Destroy(Queue* queue);

    // The queue's clock, in microseconds.
    u64 Now(Queue* queue);

    // Runs fn(data) on the context's thread during its next frame.
    void Call(Queue* queue, void (*fn)(void* data), void* data);

    u32 DrainCalls(Queue* queue);
}
