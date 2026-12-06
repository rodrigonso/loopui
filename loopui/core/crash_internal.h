#pragma once
#include "loopui/core/crash.h"

namespace Crash::Internal
{
    struct Notes
    {
        u64 UiThread;
        u32 Frame;
        Crash::Phase Phase;
        const SChar* Element;
        const SChar* Parent;
        SChar Command[192];
    };
    extern Notes g_notes;

    using FailHandlerFn = void (*)(const SChar* message, const char* expression, const char* file, int line);
    void SetFailHandler(FailHandlerFn handler);
    const char* FindRegion(u64 address);
}
