#pragma once
#include <stddef.h>
#include <stdint.h>
#include "loopui/core/types/synchronization.h"

struct SArena
{
    void* Base;
    size_t Reserved;
    size_t Committed;
    size_t Used;
    size_t PeakUsed;
    SLock Lock = {};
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

SArena SArena_MakeSmall();

SArena SArena_MakeWithReserve(size_t reserveBytes);

void* SArena_Alloc(SArena* a, size_t size, size_t alignment);

void SArena_Reset(SArena* a);

void SArena_GuardResets(SArena* a, const char* what);
void SArena_Restore(SArena* a, size_t pos);
void SArena_ResetAndDecommit(SArena* a);

size_t SArena_TakePeakUsed(SArena* a);

void SArena_ResetWithRetention(SArena* a, SArenaRetentionState* state, size_t minimumRetainedBytes, size_t minimumTrimBytes);

void SArena_DecommitAbove(SArena* a, size_t retainBytes);

void SArena_Release(SArena* a);

#define SArena_PushStruct(arena, s) (s*)SArena_Alloc(arena, sizeof(s), alignof(s))
#define SArena_PushAndZeroStruct(arena, s) (s*)memset(SArena_Alloc(arena, sizeof(s), alignof(s)), 0, sizeof(s))

void SArena_CommitWithoutUsing(SArena* a, size_t targetCommitBytes, size_t alignment);
u32 SArena_GetCommittedUnused(SArena* a);
void SArena_AddBytesUsed(SArena* a, size_t used);
