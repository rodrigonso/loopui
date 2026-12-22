#pragma once
#include "loopui/core/types/basictypes.h"

struct SArena;

namespace EventQueue
{
    struct Queue;

    Queue* Current();

    Queue* Create(SArena* arena, void (*wake)(void* user) = nullptr, void* user = nullptr);
    void Destroy(Queue* queue);

    u64 Now(Queue* queue);

    void Call(Queue* queue, void (*fn)(void* data), void* data);

    u32 DrainCalls(Queue* queue);
}
