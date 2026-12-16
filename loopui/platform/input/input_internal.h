#pragma once
#include "loopui/platform/input/input.h"

namespace Input::Internal
{
    struct Gestures
    {
        u32 Buttons = 0;
        u32 Contacts = 0;
        u32 Keys = 0;
        bool Scrolling = false;
        bool Magnifying = false;
        bool Dropping = false;

        bool Held() const { return Buttons || Contacts || Keys || Scrolling || Magnifying || Dropping; }
        // Passive pointer motion is not an interaction.
        bool Track(const Event& event);
    };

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
        return { .Kind = EventKind::Key, .Modifiers = modifiers, .Key = key, .KeyPhase = phase };
    }

    inline Event TextEvent(u32 scalar) { return { .Kind = EventKind::Text, .CodePoint = scalar }; }

    inline Event ScrollEvent(const ScrollDelta& delta, u16 modifiers)
    {
        return { .Kind = EventKind::Scroll, .Modifiers = modifiers, .ScrollDeltaX = delta.X, .ScrollDeltaY = delta.Y,
            .ScrollUnit = delta.Unit, .GesturePhase = delta.Phase };
    }

    inline Event MagnifyEvent(const MagnifyDelta& delta, u16 modifiers)
    {
        return { .Kind = EventKind::Magnify, .Modifiers = modifiers, .GesturePhase = delta.Phase, .MagnifyDelta = delta.Delta };
    }

    // Platform-specific display names for keys whose labels differ between Windows and macOS.
    const SChar* GetPlatformKeyCodeDisplayName(KeyCode code);
}
