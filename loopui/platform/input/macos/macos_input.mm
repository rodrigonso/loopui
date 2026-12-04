#include "loopui/pch_platform.h"

#import <AppKit/AppKit.h>

#include "loopui/platform/input/input.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/platform/input/macos/macos_input_internal.h"
#include "loopui/core/types/arena.h"

namespace
{
    void OnMainThreadSync(dispatch_block_t block)
    {
        if ([NSThread isMainThread])
        {
            block();
            return;
        }
        dispatch_sync(dispatch_get_main_queue(), block);
    }

    u32 TopRowDigitForKeyCode(u16 keyCode)
    {
        switch (keyCode)
        {
        case 18: return u'1';
        case 19: return u'2';
        case 20: return u'3';
        case 21: return u'4';
        case 23: return u'5';
        case 22: return u'6';
        case 26: return u'7';
        case 28: return u'8';
        case 25: return u'9';
        case 29: return u'0';
        default: return 0;
        }
    }

    u32 LatinLetterFallbackForKeyCode(u16 keyCode)
    {
        // ANSI macOS keycodes 0..46 fallback for non-Latin layouts (Cyrillic, Greek, Arabic, CJK).
        static constexpr char c_letters[48] = {
            'a', 's', 'd', 'f', 'h', 'g', 'z', 'x', 'c', 'v', 0,   'b', 'q', 'w', 'e', 'r',
            'y', 't', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   'o',
            'u', 0,   'i', 'p', 0,   'l', 'j', 0,   'k', 0,   0,   0,   0,   'n', 'm', 0,
        };
        return keyCode < 48 ? (u32)c_letters[keyCode] : 0;
    }

    const SChar* KeyCodeDisplayName(Input::KeyCode code)
    {
        using Input::KeyCode;

        if (const SChar* common = Input::Internal::GetCommonKeyCodeDisplayName(code)) return common;
        if (code >= KeyCode::Numpad0 && code <= KeyCode::Numpad9)
        {
            static constexpr const SChar* c_numpadDigits[10] = {
                S("Num 0"), S("Num 1"), S("Num 2"), S("Num 3"), S("Num 4"),
                S("Num 5"), S("Num 6"), S("Num 7"), S("Num 8"), S("Num 9"),
            };
            return c_numpadDigits[(u16)code - (u16)KeyCode::Numpad0];
        }
        switch (code)
        {
        case KeyCode::Backspace:      return S("⌫");
        case KeyCode::Tab:            return S("⇥");
        case KeyCode::Enter:          return S("↩");
        case KeyCode::Escape:         return S("⎋");
        case KeyCode::PageUp:         return S("⇞");
        case KeyCode::PageDown:       return S("⇟");
        case KeyCode::End:            return S("↘");
        case KeyCode::Home:           return S("↖");
        case KeyCode::ArrowLeft:      return S("←");
        case KeyCode::ArrowUp:        return S("↑");
        case KeyCode::ArrowRight:     return S("→");
        case KeyCode::ArrowDown:      return S("↓");
        case KeyCode::Insert:         return S("Help");
        case KeyCode::Delete:         return S("⌦");
        case KeyCode::ShiftLeft:      return S("Left Shift");
        case KeyCode::ShiftRight:     return S("Right Shift");
        case KeyCode::ControlLeft:    return S("Left Control");
        case KeyCode::ControlRight:   return S("Right Control");
        case KeyCode::AltLeft:        return S("Left Option");
        case KeyCode::AltRight:       return S("Right Option");
        case KeyCode::SuperLeft:      return S("Left Command");
        case KeyCode::SuperRight:     return S("Right Command");
        case KeyCode::NumpadAdd:      return S("Num +");
        case KeyCode::NumpadSubtract: return S("Num -");
        case KeyCode::NumpadMultiply: return S("Num *");
        case KeyCode::NumpadDivide:   return S("Num /");
        case KeyCode::NumpadDecimal:  return S("Num .");
        case KeyCode::NumpadEquals:   return S("Num =");
        case KeyCode::NumpadEnter:    return S("Num ↩");
        default:                      return nullptr;
        }
    }
}

Input::Key Input::Internal::TranslateKeyCode(u16 nativeKeyCode)
{
    using KC = Input::KeyCode;
    switch (nativeKeyCode)
    {
    case 36:  return Key::FromCode(KC::Enter);
    case 48:  return Key::FromCode(KC::Tab);
    case 49:  return Key::FromCode(KC::Space);
    case 51:  return Key::FromCode(KC::Backspace);
    case 53:  return Key::FromCode(KC::Escape);
    case 54:  return Key::FromCode(KC::SuperRight);
    case 55:  return Key::FromCode(KC::SuperLeft);
    case 56:  return Key::FromCode(KC::ShiftLeft);
    case 57:  return Key::FromCode(KC::CapsLock);
    case 58:  return Key::FromCode(KC::AltLeft);
    case 59:  return Key::FromCode(KC::ControlLeft);
    case 60:  return Key::FromCode(KC::ShiftRight);
    case 61:  return Key::FromCode(KC::AltRight);
    case 62:  return Key::FromCode(KC::ControlRight);
    case 64:  return Key::FromCode(KC::F17);
    case 65:  return Key::FromCode(KC::NumpadDecimal);
    case 67:  return Key::FromCode(KC::NumpadMultiply);
    case 69:  return Key::FromCode(KC::NumpadAdd);
    case 71:  return Key::FromCode(KC::NumLock);
    case 75:  return Key::FromCode(KC::NumpadDivide);
    case 76:  return Key::FromCode(KC::NumpadEnter);
    case 78:  return Key::FromCode(KC::NumpadSubtract);
    case 79:  return Key::FromCode(KC::F18);
    case 80:  return Key::FromCode(KC::F19);
    case 81:  return Key::FromCode(KC::NumpadEquals);
    case 82: case 83: case 84: case 85: case 86: case 87: case 88: case 89:
              return Key::FromCode((KC)((u16)KC::Numpad0 + (nativeKeyCode - 82)));
    case 90:  return Key::FromCode(KC::F20);
    case 91:  return Key::FromCode(KC::Numpad8);
    case 92:  return Key::FromCode(KC::Numpad9);
    case 96:  return Key::FromCode(KC::F5);
    case 97:  return Key::FromCode(KC::F6);
    case 98:  return Key::FromCode(KC::F7);
    case 99:  return Key::FromCode(KC::F3);
    case 100: return Key::FromCode(KC::F8);
    case 101: return Key::FromCode(KC::F9);
    case 103: return Key::FromCode(KC::F11);
    case 105: return Key::FromCode(KC::F13);
    case 106: return Key::FromCode(KC::F16);
    case 107: return Key::FromCode(KC::F14);
    case 109: return Key::FromCode(KC::F10);
    case 111: return Key::FromCode(KC::F12);
    case 113: return Key::FromCode(KC::F15);
    case 114: return Key::FromCode(KC::Insert);
    case 115: return Key::FromCode(KC::Home);
    case 116: return Key::FromCode(KC::PageUp);
    case 117: return Key::FromCode(KC::Delete);
    case 118: return Key::FromCode(KC::F4);
    case 119: return Key::FromCode(KC::End);
    case 120: return Key::FromCode(KC::F2);
    case 121: return Key::FromCode(KC::PageDown);
    case 122: return Key::FromCode(KC::F1);
    case 123: return Key::FromCode(KC::ArrowLeft);
    case 124: return Key::FromCode(KC::ArrowRight);
    case 125: return Key::FromCode(KC::ArrowDown);
    case 126: return Key::FromCode(KC::ArrowUp);
    default:  return {};
    }
}

Input::Key Input::Internal::TranslateEventKey(NSEvent* event)
{
    if (!event) return {};
    const u16 keyCode = (u16)event.keyCode;
    if (const Key codeKey = TranslateKeyCode(keyCode); codeKey.IsKeyCode()) return codeKey;

    if (const u32 digit = TopRowDigitForKeyCode(keyCode)) return Keys::Character(digit);

    NSString* chars = [event charactersIgnoringModifiers];
    if (chars && chars.length == 1)
    {
        const u32 ch = (u32)[chars characterAtIndex:0];
        if ((ch >= 0x20 && ch < 0x7F) || (ch >= 0xA0 && ch <= 0xFF))
            return Keys::Character(LowercaseChar(ch));
    }

    if (const u32 fallback = LatinLetterFallbackForKeyCode(keyCode)) return Keys::Character(fallback);
    return {};
}

u16 Input::Internal::TranslateModifierFlags(u64 nativeFlags)
{
    u16 result = 0;
    if (nativeFlags & NSEventModifierFlagShift) result |= Modifier::Shift;
    if (nativeFlags & NSEventModifierFlagControl) result |= Modifier::Control;
    if (nativeFlags & NSEventModifierFlagOption) result |= Modifier::Alt;
    if (nativeFlags & NSEventModifierFlagCommand) result |= Modifier::Super;
    return result;
}

Input::GesturePhase Input::Internal::TranslateEventPhase(u64 phase, u64 momentumPhase)
{
    const NSEventPhase nativeMomentum = (NSEventPhase)momentumPhase;
    if (nativeMomentum != NSEventPhaseNone)
    {
        if (nativeMomentum & NSEventPhaseCancelled) return GesturePhase::Cancelled;
        if (nativeMomentum & NSEventPhaseEnded) return GesturePhase::Ended;
        return GesturePhase::Momentum;
    }

    const NSEventPhase nativePhase = (NSEventPhase)phase;
    if (nativePhase & NSEventPhaseCancelled) return GesturePhase::Cancelled;
    if (nativePhase & NSEventPhaseEnded) return GesturePhase::Ended;
    if (nativePhase & (NSEventPhaseBegan | NSEventPhaseMayBegin)) return GesturePhase::Began;
    if (nativePhase & (NSEventPhaseChanged | NSEventPhaseStationary)) return GesturePhase::Changed;
    return GesturePhase::None;
}

Input::ScrollDelta Input::Internal::TranslateScrollDelta(f64 deltaX, f64 deltaY, bool precise, GesturePhase phase)
{
    return { (f32)deltaX, (f32)-deltaY, precise ? ScrollUnit::Pixel : ScrollUnit::Line, phase };
}

u32 Input::GetDoubleClickTimeMs()
{
    static u32 cached = 0;
    __block u32 result = SAtomicLoad(&cached);
    if (result != 0) return result;

    OnMainThreadSync(^{
        f64 intervalMs = [NSEvent doubleClickInterval] * 1000.0;
        if (intervalMs < 1.0) intervalMs = 1.0;
        if (intervalMs > (f64)UINT32_MAX) intervalMs = (f64)UINT32_MAX;
        result = (u32)(intervalMs + 0.5);
    });
    SAtomicStore(&cached, result);
    return result;
}

u16 Input::GetPrimaryModifier() { return Modifier::Super; }

u16 Input::GetMultiSelectModifier() { return Modifier::Super; }

const SChar* Input::GetKeyDisplayName(Key key)
{
    if (!IsValidKey(key)) return nullptr;
    if (key.IsCharacter())
    {
        thread_local SChar result[3] = {};
        const u32 count = SChar_EncodeUtf16(UppercaseChar(key.AsCharacter()), result);
        result[count] = 0;
        return result;
    }
    return KeyCodeDisplayName(key.AsKeyCode());
}

const SChar* Input::GetModifierDisplayName(u16 modifier)
{
    switch (modifier)
    {
    case Modifier::Control: return S("⌃");
    case Modifier::Alt:     return S("⌥");
    case Modifier::Shift:   return S("⇧");
    case Modifier::Primary:
    case Modifier::Super:   return S("⌘");
    default:                return nullptr;
    }
}

const SChar* Input::GetKeyChordSeparator() { return S(""); }

u32 Input::GetModifierDisplayOrder(const u16** outOrder)
{
    static constexpr u16 c_order[] = { Modifier::Control, Modifier::Alt, Modifier::Shift, Modifier::Primary, Modifier::Super };
    *outOrder = c_order;
    return (u32)(sizeof(c_order) / sizeof(c_order[0]));
}

bool Input::Internal::Clipboard::SetText(const SChar* text, u32 length)
{
    if (!text || length == 0) return false;
    __block bool success = false;
    OnMainThreadSync(^{
        NSString* value = [[NSString alloc] initWithCharacters:(const unichar*)text length:(NSUInteger)length];
        NSPasteboard* pasteboard = [NSPasteboard generalPasteboard];
        [pasteboard clearContents];
        success = [pasteboard setString:value forType:NSPasteboardTypeString];
    });
    return success;
}

SChar* Input::Internal::Clipboard::GetText(SArena* arena, u32* outLength)
{
    if (outLength) *outLength = 0;
    if (!arena) return nullptr;
    __block NSString* pasteboardText = nil;
    OnMainThreadSync(^{
        pasteboardText = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
        pasteboardText = [pasteboardText copy];
    });
    if (!pasteboardText || pasteboardText.length == 0) return nullptr;

    const NSUInteger nativeLength = pasteboardText.length;
    SChar* result = (SChar*)SArena_Alloc(arena, ((u64)nativeLength + 1) * sizeof(SChar), alignof(SChar));
    [pasteboardText getCharacters:(unichar*)result range:NSMakeRange(0, nativeLength)];
    result[nativeLength] = 0;
    if (outLength) *outLength = (u32)nativeLength;
    return result;
}
