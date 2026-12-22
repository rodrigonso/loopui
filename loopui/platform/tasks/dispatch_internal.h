#pragma once
#include "loopui/core/types/basictypes.h"

struct SArena;

namespace Tasks::Backend
{
    using FireFn = void (*)(u32 index, u32 generation);
    void Initialize(SArena* permanentArena, u32 maxEntries, FireFn fire);
    void Shutdown();

    void* Schedule(u32 index, u32 generation, u32 delayMs);
    void Release(void* native);
    void Disarm(void* native);
    void Wait(void* native);
}
