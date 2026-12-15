#pragma once
#include "loopui/core/types/schar.h"

namespace FileSystem::Internal
{
    SChar PathSeparator();
    u32 RootLength(const SChar* path, u32 length);
    bool IsSinglePathComponent(const SChar* name);
    bool CopyFileTo(const SChar* source, const SChar* destination);
}
