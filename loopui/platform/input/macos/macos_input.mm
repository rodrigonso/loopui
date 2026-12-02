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

    bool IsBindableScalar(u32 scalar) { return Input::IsUnicodeScalar(scalar) && scalar >= 0x20 && !(scalar >= 0x7F && scalar <= 0x9F); }

    u32 DecodeSingleBindableScalar(NSString* text)
    {
        if (!text || text.length == 0) return 0;

        const NSUInteger length = text.length;
        const SChar first = (SChar)[text characterAtIndex:0];
        u32 scalar = first;
        NSUInteger consumedUnits = 1;

        if (SChar_IsHighSurrogate(first))
        {
            if (length < 2) return 0;
            const SChar low = (SChar)[text characterAtIndex:1];
            if (!SChar_IsLowSurrogate(low)) return 0;
            scalar = SChar_DecodeSurrogatePair(first, low);
            consumedUnits = 2;
        }
        else if (SChar_IsLowSurrogate(first))
        {
            return 0;
        }

        return length == consumedUnits && IsBindableScalar(scalar) ? scalar : 0;
    }

    u32 MapScalarCase(u32 scalar, bool uppercase)
    {
        if (scalar < 0x80)
        {
            if (uppercase) return (scalar >= 'a' && scalar <= 'z') ? scalar - ('a' - 'A') : scalar;
            return (scalar >= 'A' && scalar <= 'Z') ? scalar + ('a' - 'A') : scalar;
        }

        @autoreleasepool
        {
            SChar source[3] = {};
            const u32 sourceLength = SChar_EncodeUtf16(scalar, source);
            NSString* value = [[NSString alloc] initWithCharacters:(const unichar*)source length:(NSUInteger)sourceLength];
            static NSLocale* const invariant = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
            NSString* mapped = uppercase ? [value uppercaseStringWithLocale:invariant] : [value lowercaseStringWithLocale:invariant];
            const u32 result = DecodeSingleBindableScalar(mapped);
            return result != 0 ? result : scalar;
        }
    }

    u32 LowercaseScalar(u32 scalar) { return MapScalarCase(scalar, false); }
    u32 UppercaseScalar(u32 scalar) { return MapScalarCase(scalar, true); }

    NSEventModifierFlags CharacterModifierFlags(NSEventModifierFlags nativeFlags)
    {
        return nativeFlags & (NSEventModifierFlagCapsLock | NSEventModifierFlagShift | NSEventModifierFlagOption);
    }

    NSEventModifierFlags NativeCharacterModifierFlags(u16 modifiers)
    {
        NSEventModifierFlags result = 0;
        if (modifiers & Input::Modifier::Shift) result |= NSEventModifierFlagShift;
        if (modifiers & Input::Modifier::Alt) result |= NSEventModifierFlagOption;
        return result;
    }

    u32 BitCount(u16 value)
    {
        u32 count = 0;
        while (value)
        {
            count += value & 1;
            value >>= 1;
        }
        return count;
    }

    const SChar* EncodeScalarDisplayName(u32 scalar)
    {
        if (!Input::IsUnicodeScalar(scalar)) return nullptr;

        thread_local SChar result[3] = {};
        const u32 length = SChar_EncodeUtf16(UppercaseScalar(scalar), result);
        result[length] = 0;
        return result;
    }

    const SChar* KeyCodeDisplayName(Input::KeyCode code)
    {
        using Input::KeyCode;

        switch (code)
        {
        case KeyCode::Backspace:
            return S("⌫");
        case KeyCode::Tab:
            return S("⇥");
        case KeyCode::Enter:
            return S("↩");
        case KeyCode::Escape:
            return S("⎋");
        case KeyCode::Space:
            return S("Space");
        case KeyCode::PageUp:
            return S("⇞");
        case KeyCode::PageDown:
            return S("⇟");
        case KeyCode::End:
            return S("↘");
        case KeyCode::Home:
            return S("↖");
        case KeyCode::ArrowLeft:
            return S("←");
        case KeyCode::ArrowUp:
            return S("↑");
        case KeyCode::ArrowRight:
            return S("→");
        case KeyCode::ArrowDown:
            return S("↓");
        case KeyCode::Insert:
            return S("Help");
        case KeyCode::Delete:
            return S("⌦");
        case KeyCode::ShiftLeft:
            return S("Left Shift");
        case KeyCode::ShiftRight:
            return S("Right Shift");
        case KeyCode::ControlLeft:
            return S("Left Control");
        case KeyCode::ControlRight:
            return S("Right Control");
        case KeyCode::AltLeft:
            return S("Left Option");
        case KeyCode::AltRight:
            return S("Right Option");
        case KeyCode::SuperLeft:
            return S("Left Command");
        case KeyCode::SuperRight:
            return S("Right Command");
        case KeyCode::CapsLock:
            return S("Caps Lock");
        case KeyCode::NumLock:
            return S("Num Lock");
        case KeyCode::ScrollLock:
            return S("Scroll Lock");
        case KeyCode::Numpad0:
            return S("Num 0");
        case KeyCode::Numpad1:
            return S("Num 1");
        case KeyCode::Numpad2:
            return S("Num 2");
        case KeyCode::Numpad3:
            return S("Num 3");
        case KeyCode::Numpad4:
            return S("Num 4");
        case KeyCode::Numpad5:
            return S("Num 5");
        case KeyCode::Numpad6:
            return S("Num 6");
        case KeyCode::Numpad7:
            return S("Num 7");
        case KeyCode::Numpad8:
            return S("Num 8");
        case KeyCode::Numpad9:
            return S("Num 9");
        case KeyCode::NumpadAdd:
            return S("Num +");
        case KeyCode::NumpadSubtract:
            return S("Num -");
        case KeyCode::NumpadMultiply:
            return S("Num *");
        case KeyCode::NumpadDivide:
            return S("Num /");
        case KeyCode::NumpadDecimal:
            return S("Num .");
        case KeyCode::NumpadEquals:
            return S("Num =");
        case KeyCode::NumpadEnter:
            return S("Num ↩");
        case KeyCode::F1:
            return S("F1");
        case KeyCode::F2:
            return S("F2");
        case KeyCode::F3:
            return S("F3");
        case KeyCode::F4:
            return S("F4");
        case KeyCode::F5:
            return S("F5");
        case KeyCode::F6:
            return S("F6");
        case KeyCode::F7:
            return S("F7");
        case KeyCode::F8:
            return S("F8");
        case KeyCode::F9:
            return S("F9");
        case KeyCode::F10:
            return S("F10");
        case KeyCode::F11:
            return S("F11");
        case KeyCode::F12:
            return S("F12");
        case KeyCode::F13:
            return S("F13");
        case KeyCode::F14:
            return S("F14");
        case KeyCode::F15:
            return S("F15");
        case KeyCode::F16:
            return S("F16");
        case KeyCode::F17:
            return S("F17");
        case KeyCode::F18:
            return S("F18");
        case KeyCode::F19:
            return S("F19");
        case KeyCode::F20:
            return S("F20");
        case KeyCode::F21:
            return S("F21");
        case KeyCode::F22:
            return S("F22");
        case KeyCode::F23:
            return S("F23");
        case KeyCode::F24:
            return S("F24");
        case KeyCode::PrintScreen:
            return S("Print Screen");
        case KeyCode::Pause:
            return S("Pause");
        case KeyCode::Menu:
            return S("Menu");
        case KeyCode::None:
        case KeyCode::Count:
            break;
        }
        return nullptr;
    }
}

Input::Key Input::Internal::TranslateKeyCode(u16 nativeKeyCode)
{
    using Input::Key;
    using Input::KeyCode;

    switch (nativeKeyCode)
    {
    case 36:
        return Input::Keys::Enter;
    case 48:
        return Input::Keys::Tab;
    case 51:
        return Input::Keys::Backspace;
    case 53:
        return Input::Keys::Escape;
    case 54:
        return Key::FromCode(KeyCode::SuperRight);
    case 55:
        return Key::FromCode(KeyCode::SuperLeft);
    case 56:
        return Input::Keys::ShiftLeft;
    case 57:
        return Key::FromCode(KeyCode::CapsLock);
    case 58:
        return Input::Keys::AltLeft;
    case 59:
        return Input::Keys::ControlLeft;
    case 60:
        return Input::Keys::ShiftRight;
    case 61:
        return Input::Keys::AltRight;
    case 62:
        return Input::Keys::ControlRight;
    case 64:
        return Key::FromCode(KeyCode::F17);
    case 65:
        return Key::FromCode(KeyCode::NumpadDecimal);
    case 67:
        return Key::FromCode(KeyCode::NumpadMultiply);
    case 69:
        return Key::FromCode(KeyCode::NumpadAdd);
    case 71:
        return Key::FromCode(KeyCode::NumLock);
    case 75:
        return Key::FromCode(KeyCode::NumpadDivide);
    case 76:
        return Key::FromCode(KeyCode::NumpadEnter);
    case 78:
        return Key::FromCode(KeyCode::NumpadSubtract);
    case 79:
        return Key::FromCode(KeyCode::F18);
    case 80:
        return Key::FromCode(KeyCode::F19);
    case 81:
        return Key::FromCode(KeyCode::NumpadEquals);
    case 82:
        return Key::FromCode(KeyCode::Numpad0);
    case 83:
        return Key::FromCode(KeyCode::Numpad1);
    case 84:
        return Key::FromCode(KeyCode::Numpad2);
    case 85:
        return Key::FromCode(KeyCode::Numpad3);
    case 86:
        return Key::FromCode(KeyCode::Numpad4);
    case 87:
        return Key::FromCode(KeyCode::Numpad5);
    case 88:
        return Key::FromCode(KeyCode::Numpad6);
    case 89:
        return Key::FromCode(KeyCode::Numpad7);
    case 90:
        return Key::FromCode(KeyCode::F20);
    case 91:
        return Key::FromCode(KeyCode::Numpad8);
    case 92:
        return Key::FromCode(KeyCode::Numpad9);
    case 96:
        return Key::FromCode(KeyCode::F5);
    case 97:
        return Key::FromCode(KeyCode::F6);
    case 98:
        return Key::FromCode(KeyCode::F7);
    case 99:
        return Key::FromCode(KeyCode::F3);
    case 100:
        return Key::FromCode(KeyCode::F8);
    case 101:
        return Key::FromCode(KeyCode::F9);
    case 103:
        return Key::FromCode(KeyCode::F11);
    case 105:
        return Key::FromCode(KeyCode::F13);
    case 106:
        return Key::FromCode(KeyCode::F16);
    case 107:
        return Key::FromCode(KeyCode::F14);
    case 109:
        return Key::FromCode(KeyCode::F10);
    case 111:
        return Key::FromCode(KeyCode::F12);
    case 113:
        return Key::FromCode(KeyCode::F15);
    case 114:
        return Input::Keys::Insert;
    case 115:
        return Input::Keys::Home;
    case 116:
        return Input::Keys::PageUp;
    case 117:
        return Input::Keys::Delete;
    case 118:
        return Key::FromCode(KeyCode::F4);
    case 119:
        return Input::Keys::End;
    case 120:
        return Key::FromCode(KeyCode::F2);
    case 121:
        return Input::Keys::PageDown;
    case 122:
        return Key::FromCode(KeyCode::F1);
    case 123:
        return Input::Keys::ArrowLeft;
    case 124:
        return Input::Keys::ArrowRight;
    case 125:
        return Input::Keys::ArrowDown;
    case 126:
        return Input::Keys::ArrowUp;
    default:
        return {};
    }
}

Input::Key Input::Internal::TranslateEventKey(NSEvent* event, u16* outConsumedModifiers)
{
    if (outConsumedModifiers) *outConsumedModifiers = 0;
    if (!event) return {};

    Input::Key key = TranslateKeyCode((u16)event.keyCode);
    if (key.IsKeyCode())
    {
        return key;
    }

    const NSEventModifierFlags nativeFlags = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
    NSEventModifierFlags characterFlags = CharacterModifierFlags(nativeFlags);
    u32 scalar = DecodeSingleBindableScalar([event charactersByApplyingModifiers:characterFlags]);
    // Option on a dead key, such as ` or e on a US layout, gives no character. Name the key by what
    // it types without Option and leave Option to the chord, so Cmd+Option+` still matches.
    u16 characterModifiers = Input::Modifier::Shift | Input::Modifier::Alt;
    if (scalar == 0 && (characterFlags & NSEventModifierFlagOption))
    {
        characterFlags &= ~NSEventModifierFlagOption;
        scalar = DecodeSingleBindableScalar([event charactersByApplyingModifiers:characterFlags]);
        characterModifiers = Input::Modifier::Shift;
    }
    if (scalar == 0) return {};
    scalar = LowercaseScalar(scalar);

    const u16 relevantModifiers = TranslateModifierFlags((u64)nativeFlags) & characterModifiers;
    const NSEventModifierFlags requiredNativeFlags = nativeFlags & NSEventModifierFlagCapsLock;

    u16 bestConsumed = 0;
    bool found = false;
    for (u16 subset = 0; subset <= relevantModifiers; subset++)
    {
        if ((subset & ~relevantModifiers) != 0) continue;

        NSString* candidate = [event charactersByApplyingModifiers:requiredNativeFlags | NativeCharacterModifierFlags(subset)];
        const u32 candidateScalar = DecodeSingleBindableScalar(candidate);
        if (candidateScalar == 0 || LowercaseScalar(candidateScalar) != scalar)
        {
            continue;
        }

        if (!found || BitCount(subset) < BitCount(bestConsumed))
        {
            bestConsumed = subset;
            found = true;
        }
    }

    if (outConsumedModifiers)
    {
        *outConsumedModifiers = found ? bestConsumed : relevantModifiers;
    }
    return Input::Keys::Character(scalar);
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

Input::ScrollDelta Input::Internal::TranslateScrollDelta(f64 deltaX, f64 deltaY, bool precise)
{
    ScrollDelta result = {};
    result.X = (f32)deltaX;
    result.Y = (f32)-deltaY;
    result.Unit = precise ? ScrollUnit::Pixel : ScrollUnit::Line;
    return result;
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

u32 Input::Internal::LowercaseCharacter(u32 scalar) { return LowercaseScalar(scalar); }

u32 Input::Internal::GetPlatformBindings(const PlatformBinding** outBindings)
{
    namespace Ids = Input::Internal::ActionIds;

    static constexpr PlatformBinding c_bindings[] = {
        { Ids::Copy, { Keys::Character(u'c'), Modifier::Primary } },
        { Ids::Cut, { Keys::Character(u'x'), Modifier::Primary } },
        { Ids::Paste, { Keys::Character(u'v'), Modifier::Primary } },
        { Ids::SelectAll, { Keys::Character(u'a'), Modifier::Primary } },
        { Ids::Undo, { Keys::Character(u'z'), Modifier::Primary } },
        { Ids::Redo, { Keys::Character(u'z'), Modifier::Primary | Modifier::Shift } },
        { Ids::DeleteWordPrevious, { Keys::Backspace, Modifier::Alt } },
        { Ids::DeleteWordNext, { Keys::Delete, Modifier::Alt } },
        { Ids::MoveWordPrevious, { Keys::ArrowLeft, Modifier::Alt }, Modifier::Shift },
        { Ids::MoveWordNext, { Keys::ArrowRight, Modifier::Alt }, Modifier::Shift },
        { Ids::MoveLineStart, { Keys::ArrowLeft, Modifier::Primary }, Modifier::Shift },
        { Ids::MoveLineEnd, { Keys::ArrowRight, Modifier::Primary }, Modifier::Shift },
        { Ids::MoveDocumentStart, { Keys::ArrowUp, Modifier::Primary }, Modifier::Shift },
        { Ids::MoveDocumentEnd, { Keys::ArrowDown, Modifier::Primary }, Modifier::Shift },
        { Ids::MoveDocumentStart, { Keys::Home, 0 }, Modifier::Shift },
        { Ids::MoveDocumentEnd, { Keys::End, 0 }, Modifier::Shift },
        { Ids::NewTab, { Keys::Character(u't'), Modifier::Primary } },
        { Ids::CloseTab, { Keys::Character(u'w'), Modifier::Primary } },
        { Ids::NextTab, { Keys::Character(u'}'), Modifier::Primary } },
        { Ids::PreviousTab, { Keys::Character(u'{'), Modifier::Primary } },
        { Ids::SelectTab1, { Keys::Character(u'1'), Modifier::Primary } },
        { Ids::SelectTab1, { Key::FromCode(KeyCode::Numpad1), Modifier::Primary } },
        { Ids::SelectTab2, { Keys::Character(u'2'), Modifier::Primary } },
        { Ids::SelectTab2, { Key::FromCode(KeyCode::Numpad2), Modifier::Primary } },
        { Ids::SelectTab3, { Keys::Character(u'3'), Modifier::Primary } },
        { Ids::SelectTab3, { Key::FromCode(KeyCode::Numpad3), Modifier::Primary } },
        { Ids::SelectTab4, { Keys::Character(u'4'), Modifier::Primary } },
        { Ids::SelectTab4, { Key::FromCode(KeyCode::Numpad4), Modifier::Primary } },
        { Ids::SelectTab5, { Keys::Character(u'5'), Modifier::Primary } },
        { Ids::SelectTab5, { Key::FromCode(KeyCode::Numpad5), Modifier::Primary } },
        { Ids::SelectTab6, { Keys::Character(u'6'), Modifier::Primary } },
        { Ids::SelectTab6, { Key::FromCode(KeyCode::Numpad6), Modifier::Primary } },
        { Ids::SelectTab7, { Keys::Character(u'7'), Modifier::Primary } },
        { Ids::SelectTab7, { Key::FromCode(KeyCode::Numpad7), Modifier::Primary } },
        { Ids::SelectTab8, { Keys::Character(u'8'), Modifier::Primary } },
        { Ids::SelectTab8, { Key::FromCode(KeyCode::Numpad8), Modifier::Primary } },
        { Ids::SelectTab9, { Keys::Character(u'9'), Modifier::Primary } },
        { Ids::SelectTab9, { Key::FromCode(KeyCode::Numpad9), Modifier::Primary } },
    };

    *outBindings = c_bindings;
    return (u32)(sizeof(c_bindings) / sizeof(c_bindings[0]));
}

u16 Input::GetPrimaryModifier() { return Modifier::Super; }

u16 Input::GetMultiSelectModifier() { return Modifier::Super; }

const SChar* Input::GetKeyDisplayName(Key key)
{
    if (key.IsCharacter())
    {
        return EncodeScalarDisplayName(key.AsCharacter());
    }
    if (!key.IsKeyCode()) return nullptr;
    return KeyCodeDisplayName(key.AsKeyCode());
}

const SChar* Input::GetModifierDisplayName(u16 modifier)
{
    switch (modifier)
    {
    case Modifier::Control:
        return S("⌃");
    case Modifier::Alt:
        return S("⌥");
    case Modifier::Shift:
        return S("⇧");
    case Modifier::Primary:
        return S("⌘");
    case Modifier::Super:
        return S("⌘");
    default:
        return nullptr;
    }
}

const SChar* Input::GetKeyChordSeparator() { return S(""); }

u32 Input::GetModifierDisplayOrder(const u16** outOrder)
{
    static constexpr u16 c_order[] = {
        Modifier::Control,
        Modifier::Alt,
        Modifier::Shift,
        Modifier::Primary,
        Modifier::Super,
    };
    *outOrder = c_order;
    return sizeof(c_order) / sizeof(c_order[0]);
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
