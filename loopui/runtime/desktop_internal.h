#pragma once
#include "loopui/runtime/context_internal.h"

namespace Desktop::Internal
{
    constexpr u32 MaxInputBytes = 256 * 1024;
    constexpr u32 RequestReserve = 1 << 20;
    constexpr u32 MultipleReserve = 8 << 20;

    void PresentNext();
    void Dispatch();
    void Shutdown();
}
