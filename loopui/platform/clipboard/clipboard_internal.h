#pragma once
#include "loopui/platform/clipboard/clipboard.h"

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
    bool Write(void* window, const SChar* text, u32 length);
    SChar* Read(SArena* arena, u32* outLength);
}
