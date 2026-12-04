#pragma once
#include "loopui/platform/input/input.h"

struct SArena;

namespace Input::Internal
{
    // Display names for keys whose labels are identical across platforms (Space, Lock keys, F1-F24, etc.).
    const SChar* GetCommonKeyCodeDisplayName(KeyCode code);

    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }
}
