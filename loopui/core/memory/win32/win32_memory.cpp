#include "loopui/pch_platform.h"
#include "loopui/win32.h"
#include "loopui/core/memory/memory_internal.h"

void* Memory::Reserve(u64 bytes) { return ::VirtualAlloc(nullptr, (SIZE_T)bytes, MEM_RESERVE, PAGE_READWRITE); }

bool Memory::Commit(void* address, u64 bytes) { return ::VirtualAlloc(address, (SIZE_T)bytes, MEM_COMMIT, PAGE_READWRITE) != nullptr; }

void Memory::Decommit(void* address, u64 bytes) { ::VirtualFree(address, (SIZE_T)bytes, MEM_DECOMMIT); }

void Memory::Release(void* address, u64) { ::VirtualFree(address, 0, MEM_RELEASE); }

u32 Memory::PageSize()
{
    SYSTEM_INFO info = {};
    ::GetSystemInfo(&info);
    return (u32)info.dwPageSize;
}
