#pragma once
#include "loopui/core/types/schar.h"

namespace FileSystem::Internal
{
    SChar PathSeparator();
    bool IsSinglePathComponent(const SChar* name);
}
