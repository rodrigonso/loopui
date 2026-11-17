#pragma once
#include "loopui/platform/input/input.h"

@class NSEvent;

namespace Input::Internal
{
    Key TranslateKeyCode(u16 nativeKeyCode);
    Key TranslateEventKey(NSEvent* event, u16* outConsumedModifiers = nullptr);
    u16 TranslateModifierFlags(u64 nativeFlags);
    ScrollDelta TranslateScrollDelta(f64 deltaX, f64 deltaY, bool precise);
}
