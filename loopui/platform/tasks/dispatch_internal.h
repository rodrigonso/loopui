#pragma once
#include "loopui/core/types/basictypes.h"

struct SArena;

namespace Tasks::Backend
{
    using FireFn = void (*)(u32 index, u32 generation);
    void Initialize(SArena* permanentArena, u32 maxEntries, FireFn fire);
    void Shutdown();

    // Schedules a single fire of (index, generation) after delayMs (0 = immediate pool work).
    // Returns an opaque retained handle, or nullptr on failure.
    void* Schedule(u32 index, u32 generation, u32 delayMs);
    void* Retain(void* native);
    void Release(void* native);
    void Disarm(void* native);
    void Wait(void* native);
}
