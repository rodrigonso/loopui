#pragma once
#include "loopui/core/types/schar.h"

namespace Resources::Internal
{
    using WindowsResourceResolverFn = u16 (*)(const SChar* relativePath);
    void RegisterWindowsResourceResolver(WindowsResourceResolverFn resolver);
}
