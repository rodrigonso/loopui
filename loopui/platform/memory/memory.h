#pragma once
#include "loopui/core/types/basictypes.h"

// Virtual memory: the pages an arena is built out of. This is SArena's backend seam and SArena
// is its only caller — code that needs memory should take an `SArena*`, since raw pages bypass
// the peak tracking, retention and fail-fast the arena provides.
//
// Reserve claims address space without backing it; Commit backs a sub-range of a reservation.
// Release frees the whole reservation and expects the base address Reserve returned.

namespace Memory
{
    void* Reserve(u64 bytes);
    bool Commit(void* address, u64 bytes);
    void Decommit(void* address, u64 bytes);
    void Release(void* address, u64 reservedBytes);
}
