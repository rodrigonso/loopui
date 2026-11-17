#pragma once
#include "loopui/platform/windowing/windowing.h"

namespace Windowing::Internal
{
    // Borrowed CAMetalLayer pointer. The NSWindow's content hierarchy owns it for
    // the lifetime of the handle.
    void* GetMetalLayer(Handle window);
}
