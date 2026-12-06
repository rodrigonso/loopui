#pragma once
#include "loopui/core/types/schar.h"

namespace AppResources::Internal
{
    using WindowsResourceResolverFn = u16 (*)(const SChar* relativePath);
    void RegisterWindowsResourceResolver(WindowsResourceResolverFn resolver);
}
