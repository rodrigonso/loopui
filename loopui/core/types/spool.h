#pragma once
#include "loopui/core/types/arena.h"

// ============================================================================================
// SPool: fixed-size slots for objects that come and go one at a time, such as component payloads.
// Freed slots are reused first. Slots live in 64 KB slabs in the pool's own reservation, committed
// a page at a time; a slab that empties gives its pages back, except one kept for reuse. A pool is
// used from one thread at a time, as an arena is.
// ============================================================================================

struct SPoolDesc
{
    const char* Name = nullptr; // Names the pool in failures and leak reports. Must outlive it.
    size_t SlotSize = 0;
    size_t SlotAlignment = alignof(void*); // At most a page.
    size_t Reserve = 0;                    // 0 reserves 4 GB of slabs.
};

struct SPool;

SPool* SPool_Create(const SPoolDesc& desc);
template <typename T> SPool* SPool_Create(const char* name) { return SPool_Create({ name, sizeof(T), alignof(T) }); }
void SPool_Release(SPool* pool); // null is fine; the pointer is gone afterwards

void* SPool_Alloc(SPool* pool);           // zeroed
void SPool_Free(SPool* pool, void* slot); // null is fine; debug builds fill the slot

u32 SPool_Live(const SPool* pool);
size_t SPool_Committed(const SPool* pool);
