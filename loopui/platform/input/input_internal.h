#pragma once
#include "loopui/platform/input/input.h"

namespace Input::Internal
{
    constexpr u32 KeyCodeCharacter(KeyCode code)
    {
        if (code == KeyCode::Space) return u' ';
        if (code >= KeyCode::Numpad0 && code <= KeyCode::Numpad9) return u'0' + ((u32)code - (u32)KeyCode::Numpad0);
        switch (code)
        {
        case KeyCode::NumpadAdd:      return u'+';
        case KeyCode::NumpadSubtract: return u'-';
        case KeyCode::NumpadMultiply: return u'*';
        case KeyCode::NumpadDivide:   return u'/';
        case KeyCode::NumpadDecimal:  return u'.';
        case KeyCode::NumpadEquals:   return u'=';
        default:                      return 0;
        }
    }

    inline Event KeyEvent(Key key, KeyPhase phase, u16 modifiers)
    {
        return { .Kind = EventKind::Key, .Modifiers = modifiers, .Key = key,
            .IsText = phase != KeyPhase::Release && IsTextKey(key, modifiers), .KeyPhase = phase };
    }

    inline Event TextEvent(u32 scalar) { return { .Kind = EventKind::Text, .CodePoint = scalar }; }

    // Platform-specific display names for keys whose labels differ between Windows and macOS.
    const SChar* GetPlatformKeyCodeDisplayName(KeyCode code);
}
