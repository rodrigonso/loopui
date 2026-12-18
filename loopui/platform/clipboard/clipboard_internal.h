#pragma once
#include "loopui/core/types/schar.h"

struct SArena;

namespace Clipboard::Internal
{
    bool Write(void* window, const SChar* text, u32 length);
    SChar* Read(SArena* arena, u32* outLength);
}
