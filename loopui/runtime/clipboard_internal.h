#pragma once
#include "loopui/runtime/clipboard.h"

namespace Clipboard::Internal
{
    struct Context
    {
        void* Window = nullptr;
        SArena* Storage = nullptr;
        SChar* Text = nullptr;
        u32 Length = 0;
    };

    void Bind(Context* context);
    void Shutdown();
}
