#pragma once
#include "loopui/platform/input/input.h"

#if defined(__OBJC__)
@class NSEvent;
#endif

namespace Input::Internal
{
    Key TranslateKeyCode(u16 nativeKeyCode);
#if defined(__OBJC__)
    Key TranslateEventKey(NSEvent* event);
#endif
    u16 TranslateModifierFlags(u64 nativeFlags);
    bool ModifierDown(KeyCode key, u64 nativeFlags);
    ScrollDelta TranslateScrollDelta(f64 deltaX, f64 deltaY, bool precise, GesturePhase phase = GesturePhase::None);
    GesturePhase TranslateEventPhase(u64 phase, u64 momentumPhase = 0);
}
