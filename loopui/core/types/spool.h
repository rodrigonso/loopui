#pragma once
#include "loopui/core/types/arena.h"

struct SPoolDesc
{
    const char* Name = nullptr;
    size_t SlotSize = 0;
    size_t SlotAlignment = alignof(void*);
    size_t Reserve = 0;
};

struct SPool;

SPool* SPool_Create(const SPoolDesc& desc);
template <typename T> SPool* SPool_Create(const char* name) { return SPool_Create({ name, sizeof(T), alignof(T) }); }
void SPool_Release(SPool* pool);

void* SPool_Alloc(SPool* pool);
void SPool_Free(SPool* pool, void* slot);

u32 SPool_Live(const SPool* pool);
size_t SPool_Committed(const SPool* pool);
