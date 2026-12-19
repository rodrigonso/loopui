#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Clipboard
{
    bool SetText(const SChar* text, u32 length);
    SChar* GetText(SArena* arena, u32* outLength = nullptr);
}
