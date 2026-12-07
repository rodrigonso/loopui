#pragma once
#include "loopui/core/types/basictypes.h"

namespace Memory
{
    void* Reserve(u64 bytes);
    bool Commit(void* address, u64 bytes);
    void Decommit(void* address, u64 bytes);
    void Release(void* address, u64 reservedBytes);
    u32 PageSize();
}
