#pragma once
#include "loopui/core/types/basictypes.h"

namespace EventQueue
{
    struct Queue;

    Queue* Current();

    // The queue's clock, in microseconds.
    u64 Now(Queue* queue);

    // Runs fn(data) on the context's thread during its next frame.
    void Call(Queue* queue, void (*fn)(void* data), void* data);
}
