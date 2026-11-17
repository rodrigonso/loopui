#pragma once
#include <stddef.h>
#include <stdint.h>
#include "loopui/core/types/synchronization.h"

// SArena — a bump allocator over a large virtual reservation, committed on demand.
//
// There is no per-allocation free: memory comes back in bulk via SArena_Reset or
// SArena_Restore. That is the point — lifetimes are per-phase (permanent, per-frame,
// per-component) rather than per-object.

struct SArena
{
    void* Base;
    size_t Reserved; // virtual address space reserved
    size_t Committed;
    size_t Used;
    size_t PeakUsed; // highest Used since the last SArena_TakePeakUsed
    SLock Lock = {};
    // The whole reservation of an arena that guards its resets, of which Base and Reserved are
    // then the part still ahead; null and zero otherwise. See SArena_GuardResets.
    void* GuardBase = nullptr;
    size_t GuardReserved = 0;
};

struct SArenaRetentionState
{
    static constexpr u32 HistoryCapacity = 120;
    size_t PeakHistory[HistoryCapacity] = {};
    u32 HistoryIndex = 0;
    u32 HistoryCount = 0;
};

SArena SArena_Make();

// 64 MB reservation instead of 4 GB, for per-instance component arenas.
SArena SArena_MakeSmall();

// An explicitly sized reservation, rounded up to commit granularity, for callers whose growth
// ceiling is a design decision rather than a default.
SArena SArena_MakeWithReserve(size_t reserveBytes);

void* SArena_Alloc(SArena* a, size_t size, size_t alignment);

// Rolls Used back to 0, keeping pages committed.
void SArena_Reset(SArena* a);

// Makes memory the arena has reset unreadable, so that a pointer kept across a reset faults
// where it is used instead of reading whatever was allocated there since. From here on a reset
// gives its pages back and the arena goes on in address space it has not used, starting over at
// the beginning once a quarter of the reservation is behind it: a stale pointer faults for many
// resets, not for ever. A crash report names such a fault with what, which says whose memory
// this is and how long it lasts. Costs a decommit and a commit per reset, so it is for arenas
// whose reset is a lifetime boundary callers get wrong, in builds that can afford it.
void SArena_GuardResets(SArena* a, const char* what);
void SArena_Restore(SArena* a, size_t pos);
void SArena_ResetAndDecommit(SArena* a);

// Returns and clears the high-water mark. Restore and Reset do not hide temporary
// allocations from it.
size_t SArena_TakePeakUsed(SArena* a);

// Reset, retaining the recent steady-state high-water plus headroom. Excess commitments are
// trimmed only once they age out of the rolling history.
void SArena_ResetWithRetention(SArena* a, SArenaRetentionState* state, size_t minimumRetainedBytes, size_t minimumTrimBytes);

// Decommits above max(Used, retainBytes), leaving Used unchanged — trims spike growth while
// preserving live allocations.
void SArena_DecommitAbove(SArena* a, size_t retainBytes);

// Frees the reservation itself (unlike ResetAndDecommit, which keeps it for reuse) and zeroes
// the struct. For when the arena's lifetime is over.
void SArena_Release(SArena* a);

#define SArena_PushStruct(arena, s) (s*)SArena_Alloc(arena, sizeof(s), alignof(s))
#define SArena_PushAndZeroStruct(arena, s) (s*)memset(SArena_Alloc(arena, sizeof(s), alignof(s)), 0, sizeof(s))

// Advanced: commit without claiming. Streaming backends use this when native code needs a
// writable region before the final byte count is known, then move Used via SArena_AddBytesUsed.
void SArena_CommitWithoutUsing(SArena* a, size_t targetCommitBytes, size_t alignment);
u32 SArena_GetCommittedUnused(SArena* a);
void SArena_AddBytesUsed(SArena* a, size_t used);
