#include "loopui/pch_platform.h"
#include "loopui/platform/memory/memory.h"

#include <sys/mman.h>

void* Memory::Reserve(u64 bytes)
{
    if (bytes == 0 || bytes > SIZE_MAX) return nullptr;

    void* address = ::mmap(nullptr, (size_t)bytes, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return address == MAP_FAILED ? nullptr : address;
}

bool Memory::Commit(void* address, u64 bytes)
{
    if (!address || bytes == 0 || bytes > SIZE_MAX) return false;
    return ::mprotect(address, (size_t)bytes, PROT_READ | PROT_WRITE) == 0;
}

void Memory::Decommit(void* address, u64 bytes)
{
    if (!address || bytes == 0 || bytes > SIZE_MAX) return;

    // Darwin's MADV_DONTNEED may retain the old anonymous pages. Replacing the range makes
    // decommit deterministic: the reservation stays at the same address, is inaccessible,
    // and future commits see fresh zero-filled pages.
    void* replacement = ::mmap(address, (size_t)bytes, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    S_FAIL_IF(replacement == MAP_FAILED || replacement != address, S("Memory: failed to replace decommitted pages"));
}

void Memory::Release(void* address, u64 reservedBytes)
{
    if (!address || reservedBytes == 0 || reservedBytes > SIZE_MAX) return;
    ::munmap(address, (size_t)reservedBytes);
}
