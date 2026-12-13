#pragma once
#include "loopui/platform/input/input.h"

namespace Input::Internal
{
    // Platform-specific display names for keys whose labels differ between Windows and macOS.
    const SChar* GetPlatformKeyCodeDisplayName(KeyCode code);
}
