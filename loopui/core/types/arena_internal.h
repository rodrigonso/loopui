#pragma once
#include "loopui/core/types/arena.h"

inline constexpr u32 SArena_AdaptiveHistoryFrames = 120;

u32 SArena_TakePeakLiveCount();
void SArena_CheckNoneLive();
u32 SArena_LastCreatedId();
void SArena_CheckModuleReleased(const void* moduleBase, u64 moduleSize, u32 createdAfterId);
void SArena_AddCommitted(i64 bytes);
i64 SArena_TotalCommitted();
size_t SArena_CommittedBytes(const SArena* a);
void SArena_GuardResets(SArena* a, const char* what);
