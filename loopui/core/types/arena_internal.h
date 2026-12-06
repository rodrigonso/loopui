#pragma once
#include "loopui/core/types/arena.h"

// Internal arena accounting, leak checking, and hot-reload verification hooks used by
// framework internals, Perf, the harness, and tests.
u32 SArena_TakePeakLiveCount();
void SArena_CheckNoneLive(); // Fails, naming them, when tracked arenas are still live.
u32 SArena_LastCreatedId();
void SArena_CheckModuleReleased(const void* moduleBase, u64 moduleSize, u32 createdAfterId);
void SArena_AddCommitted(i64 bytes);
i64 SArena_TotalCommitted();
