#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"

bool FileSystem::Internal::IsSinglePathComponent(const SChar* name)
{
    if (!name || name[0] == u'\0') return false;
    if (SStr_Compare(name, S(".")) == 0 || SStr_Compare(name, S("..")) == 0) return false;
    for (const SChar* p = name; *p; ++p)
    {
        if (*p == u'/' || *p == u'\\' || *p == u':') return false;
    }
    return true;
}

bool FileSystem::JoinPath(const SChar* directory, const SChar* child, SChar* outPath, u32 capacity)
{
    if (!directory || !child || !outPath || capacity == 0) return false;

    const u32 directoryLength = SStr_Length(directory);
    const bool hasTrailingSeparator =
        directoryLength > 0 && (directory[directoryLength - 1] == u'\\' || directory[directoryLength - 1] == u'/');

    u32 childOffset = 0;
    while (child[childOffset] == u'\\' || child[childOffset] == u'/')
    {
        childOffset++;
    }
    const u32 childLength = SStr_Length(child + childOffset);

    const u64 requiredLength = (u64)directoryLength + (hasTrailingSeparator ? 0 : 1) + childLength;
    if (directoryLength == 0 || childLength == 0 || requiredLength >= capacity)
    {
        outPath[0] = 0;
        return false;
    }

    const SChar separator = Internal::PathSeparator();
    SStr_CopyCounted(outPath, capacity, directory, directoryLength);
    u32 childDestination = directoryLength;
    if (hasTrailingSeparator)
    {
        outPath[directoryLength - 1] = separator;
    }
    else
    {
        outPath[childDestination++] = separator;
    }
    SStr_CopyCounted(outPath + childDestination, capacity - childDestination, child + childOffset, childLength);
    return true;
}
