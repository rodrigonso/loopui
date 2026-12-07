#pragma once
#include "loopui/platform/input/input.h"

struct SArena;

namespace Input::Internal
{
    // Platform-specific display names for keys whose labels differ between Windows and macOS.
    const SChar* GetPlatformKeyCodeDisplayName(KeyCode code);

    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }
}
