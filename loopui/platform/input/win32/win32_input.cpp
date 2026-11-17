#include "loopui/pch_platform.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/platform/input/win32/win32_input_internal.h"
#include "loopui/core/types/arena.h"

namespace
{
    constexpr UINT c_toUnicodePreserveStateFlag = 1u << 2;

    HKL g_activeKeyboardLayout = nullptr;

    HKL GetActiveKeyboardLayout() { return g_activeKeyboardLayout ? g_activeKeyboardLayout : ::GetKeyboardLayout(0); }

    bool IsKeyStateDown(SHORT state) { return (state & 0x8000) != 0; }

    bool IsByteKeyStateDown(BYTE state) { return (state & 0x80) != 0; }

    bool IsBindablePrintableScalar(u32 scalar)
    {
        return Input::IsUnicodeScalar(scalar) && scalar >= 0x20 && !(scalar >= 0x7F && scalar <= 0x9F);
    }

    // Keep binding labels locale-independent and preserve case mappings that expand to
    // multiple scalars.
    u32 MapScalarCase(u32 scalar, DWORD mapFlags)
    {
        SChar source[3] = {};
        const u32 sourceLength = SChar_EncodeUtf16(scalar, source);
        WCHAR mapped[4] = {};
        const int length = ::LCMapStringEx(LOCALE_NAME_INVARIANT, mapFlags, (const WCHAR*)source, (int)sourceLength, mapped,
            (int)(sizeof(mapped) / sizeof(mapped[0])), nullptr, nullptr, 0);
        if (length == 1 && !SChar_IsHighSurrogate((SChar)mapped[0]) && !SChar_IsLowSurrogate((SChar)mapped[0]))
        {
            return (u32)mapped[0];
        }
        if (length == 2 && SChar_IsHighSurrogate((SChar)mapped[0]) && SChar_IsLowSurrogate((SChar)mapped[1]))
        {
            return SChar_DecodeSurrogatePair((SChar)mapped[0], (SChar)mapped[1]);
        }
        return scalar;
    }

    u32 LowercaseScalar(u32 scalar) { return MapScalarCase(scalar, LCMAP_LOWERCASE); }
    u32 UppercaseScalar(u32 scalar) { return MapScalarCase(scalar, LCMAP_UPPERCASE); }

    void ClearKeyState(BYTE* state, int virtualKey) { state[virtualKey] = 0; }

    void SetKeyDown(BYTE* state, int virtualKey) { state[virtualKey] |= 0x80; }

    bool IsAltGrState(const BYTE state[256]) { return IsByteKeyStateDown(state[VK_RMENU]) && IsByteKeyStateDown(state[VK_LCONTROL]); }

    UINT ResolveVirtualKey(const Input::Internal::NativeKey& nativeKey)
    {
        UINT scanCode = nativeKey.ScanCode;
        if (nativeKey.IsExtended) scanCode |= 0xE000u;

        const UINT resolved = ::MapVirtualKeyW(scanCode, MAPVK_VSC_TO_VK_EX);
        return resolved != 0 ? resolved : nativeKey.VirtualKey;
    }

    bool TryTranslateSingleScalar(const Input::Internal::NativeKey& nativeKey, const BYTE keyboardState[256], u32* outScalar)
    {
        if (!outScalar) return false;

        WCHAR utf16[8] = {};
        const int count = ::ToUnicodeEx(nativeKey.VirtualKey, nativeKey.ScanCode, keyboardState, utf16,
            (int)(sizeof(utf16) / sizeof(utf16[0])), c_toUnicodePreserveStateFlag, GetActiveKeyboardLayout());

        if (count <= 0) return false;

        if (count == 1)
        {
            const SChar unit = (SChar)utf16[0];
            if (SChar_IsHighSurrogate(unit) || SChar_IsLowSurrogate(unit)) return false;

            const u32 scalar = (u32)unit;
            if (!IsBindablePrintableScalar(scalar)) return false;
            *outScalar = scalar;
            return true;
        }

        if (count == 2)
        {
            const SChar high = (SChar)utf16[0];
            const SChar low = (SChar)utf16[1];
            if (!SChar_IsHighSurrogate(high) || !SChar_IsLowSurrogate(low)) return false;

            const u32 scalar = SChar_DecodeSurrogatePair(high, low);
            if (!IsBindablePrintableScalar(scalar)) return false;
            *outScalar = scalar;
            return true;
        }

        return false;
    }

    void PrepareKeyboardStateForTranslation(BYTE state[256], u16 modifiers)
    {
        memset(state, 0, 256);
        if (!::GetKeyboardState(state)) return;

        const bool altGrActive = IsAltGrState(state);

        ClearKeyState(state, VK_CONTROL);
        ClearKeyState(state, VK_LCONTROL);
        ClearKeyState(state, VK_RCONTROL);
        ClearKeyState(state, VK_MENU);
        ClearKeyState(state, VK_LMENU);
        ClearKeyState(state, VK_RMENU);

        if (altGrActive)
        {
            SetKeyDown(state, VK_CONTROL);
            SetKeyDown(state, VK_LCONTROL);
            SetKeyDown(state, VK_MENU);
            SetKeyDown(state, VK_RMENU);
        }

        if (!(modifiers & Input::Modifier::Shift))
        {
            ClearKeyState(state, VK_SHIFT);
            ClearKeyState(state, VK_LSHIFT);
            ClearKeyState(state, VK_RSHIFT);
        }
    }

    bool TryTranslatePrintableKey(const Input::Internal::NativeKey& nativeKey, u16 modifiers,
        Input::Internal::KeyTranslation* outTranslation)
    {
        if (!outTranslation) return false;

        BYTE actualState[256] = {};
        PrepareKeyboardStateForTranslation(actualState, modifiers);
        SetKeyDown(actualState, nativeKey.VirtualKey);

        u32 actualScalar = 0;
        if (!TryTranslateSingleScalar(nativeKey, actualState, &actualScalar)) return false;
        actualScalar = LowercaseScalar(actualScalar);

        u16 consumedModifiers = 0;

        if (modifiers & Input::Modifier::Shift)
        {
            BYTE withoutShift[256] = {};
            memcpy(withoutShift, actualState, sizeof(withoutShift));
            ClearKeyState(withoutShift, VK_SHIFT);
            ClearKeyState(withoutShift, VK_LSHIFT);
            ClearKeyState(withoutShift, VK_RSHIFT);

            u32 withoutShiftScalar = 0;
            if (!TryTranslateSingleScalar(nativeKey, withoutShift, &withoutShiftScalar)
                || LowercaseScalar(withoutShiftScalar) != actualScalar)
            {
                consumedModifiers |= Input::Modifier::Shift;
            }
        }

        if (IsAltGrState(actualState))
        {
            BYTE withoutAltGr[256] = {};
            memcpy(withoutAltGr, actualState, sizeof(withoutAltGr));
            ClearKeyState(withoutAltGr, VK_CONTROL);
            ClearKeyState(withoutAltGr, VK_LCONTROL);
            ClearKeyState(withoutAltGr, VK_RCONTROL);
            ClearKeyState(withoutAltGr, VK_MENU);
            ClearKeyState(withoutAltGr, VK_LMENU);
            ClearKeyState(withoutAltGr, VK_RMENU);

            u32 withoutAltGrScalar = 0;
            if (!TryTranslateSingleScalar(nativeKey, withoutAltGr, &withoutAltGrScalar)
                || LowercaseScalar(withoutAltGrScalar) != actualScalar)
            {
                consumedModifiers |= Input::Modifier::Control | Input::Modifier::Alt;
            }
        }

        outTranslation->Key = Input::Key::Character(actualScalar);
        outTranslation->ConsumedModifiers = consumedModifiers;
        return true;
    }

    Input::Key FromCode(Input::KeyCode code) { return Input::Key::FromCode(code); }

    const SChar* GetKeyCodeDisplayName(Input::KeyCode code)
    {
        switch (code)
        {
        case Input::KeyCode::Backspace:
            return S("Backspace");
        case Input::KeyCode::Tab:
            return S("Tab");
        case Input::KeyCode::Enter:
            return S("Enter");
        case Input::KeyCode::Escape:
            return S("Esc");
        case Input::KeyCode::Space:
            return S("Space");
        case Input::KeyCode::PageUp:
            return S("PgUp");
        case Input::KeyCode::PageDown:
            return S("PgDn");
        case Input::KeyCode::End:
            return S("End");
        case Input::KeyCode::Home:
            return S("Home");
        case Input::KeyCode::ArrowLeft:
            return S("Left");
        case Input::KeyCode::ArrowUp:
            return S("Up");
        case Input::KeyCode::ArrowRight:
            return S("Right");
        case Input::KeyCode::ArrowDown:
            return S("Down");
        case Input::KeyCode::Insert:
            return S("Ins");
        case Input::KeyCode::Delete:
            return S("Del");
        case Input::KeyCode::ShiftLeft:
            return S("LShift");
        case Input::KeyCode::ShiftRight:
            return S("RShift");
        case Input::KeyCode::ControlLeft:
            return S("LCtrl");
        case Input::KeyCode::ControlRight:
            return S("RCtrl");
        case Input::KeyCode::AltLeft:
            return S("LAlt");
        case Input::KeyCode::AltRight:
            return S("RAlt");
        case Input::KeyCode::SuperLeft:
            return S("LWin");
        case Input::KeyCode::SuperRight:
            return S("RWin");
        case Input::KeyCode::CapsLock:
            return S("Caps Lock");
        case Input::KeyCode::NumLock:
            return S("Num Lock");
        case Input::KeyCode::ScrollLock:
            return S("Scroll Lock");
        case Input::KeyCode::Numpad0:
            return S("Num0");
        case Input::KeyCode::Numpad1:
            return S("Num1");
        case Input::KeyCode::Numpad2:
            return S("Num2");
        case Input::KeyCode::Numpad3:
            return S("Num3");
        case Input::KeyCode::Numpad4:
            return S("Num4");
        case Input::KeyCode::Numpad5:
            return S("Num5");
        case Input::KeyCode::Numpad6:
            return S("Num6");
        case Input::KeyCode::Numpad7:
            return S("Num7");
        case Input::KeyCode::Numpad8:
            return S("Num8");
        case Input::KeyCode::Numpad9:
            return S("Num9");
        case Input::KeyCode::NumpadAdd:
            return S("Num+");
        case Input::KeyCode::NumpadSubtract:
            return S("Num-");
        case Input::KeyCode::NumpadMultiply:
            return S("Num*");
        case Input::KeyCode::NumpadDivide:
            return S("Num/");
        case Input::KeyCode::NumpadDecimal:
            return S("Num.");
        case Input::KeyCode::NumpadEquals:
            return S("Num=");
        case Input::KeyCode::NumpadEnter:
            return S("Num Enter");
        case Input::KeyCode::F1:
            return S("F1");
        case Input::KeyCode::F2:
            return S("F2");
        case Input::KeyCode::F3:
            return S("F3");
        case Input::KeyCode::F4:
            return S("F4");
        case Input::KeyCode::F5:
            return S("F5");
        case Input::KeyCode::F6:
            return S("F6");
        case Input::KeyCode::F7:
            return S("F7");
        case Input::KeyCode::F8:
            return S("F8");
        case Input::KeyCode::F9:
            return S("F9");
        case Input::KeyCode::F10:
            return S("F10");
        case Input::KeyCode::F11:
            return S("F11");
        case Input::KeyCode::F12:
            return S("F12");
        case Input::KeyCode::F13:
            return S("F13");
        case Input::KeyCode::F14:
            return S("F14");
        case Input::KeyCode::F15:
            return S("F15");
        case Input::KeyCode::F16:
            return S("F16");
        case Input::KeyCode::F17:
            return S("F17");
        case Input::KeyCode::F18:
            return S("F18");
        case Input::KeyCode::F19:
            return S("F19");
        case Input::KeyCode::F20:
            return S("F20");
        case Input::KeyCode::F21:
            return S("F21");
        case Input::KeyCode::F22:
            return S("F22");
        case Input::KeyCode::F23:
            return S("F23");
        case Input::KeyCode::F24:
            return S("F24");
        case Input::KeyCode::PrintScreen:
            return S("Print Screen");
        case Input::KeyCode::Pause:
            return S("Pause");
        case Input::KeyCode::Menu:
            return S("Menu");
        default:
            return nullptr;
        }
    }
}

Input::Key Input::Internal::TranslateKeyCode(const NativeKey& nativeKey)
{
    const UINT virtualKey = ResolveVirtualKey(nativeKey);

    switch (nativeKey.VirtualKey)
    {
    case VK_SHIFT:
    {
        const UINT side = ::MapVirtualKeyW(nativeKey.ScanCode, MAPVK_VSC_TO_VK_EX);
        return FromCode(side == VK_RSHIFT ? Input::KeyCode::ShiftRight : Input::KeyCode::ShiftLeft);
    }
    case VK_CONTROL:
        return FromCode(nativeKey.IsExtended ? Input::KeyCode::ControlRight : Input::KeyCode::ControlLeft);
    case VK_MENU:
        return FromCode(nativeKey.IsExtended ? Input::KeyCode::AltRight : Input::KeyCode::AltLeft);
    case VK_RETURN:
        return FromCode(nativeKey.IsExtended ? Input::KeyCode::NumpadEnter : Input::KeyCode::Enter);
    case VK_INSERT:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad0);
        break;
    case VK_END:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad1);
        break;
    case VK_DOWN:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad2);
        break;
    case VK_NEXT:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad3);
        break;
    case VK_LEFT:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad4);
        break;
    case VK_CLEAR:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad5);
        break;
    case VK_RIGHT:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad6);
        break;
    case VK_HOME:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad7);
        break;
    case VK_UP:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad8);
        break;
    case VK_PRIOR:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::Numpad9);
        break;
    case VK_DELETE:
        if (!nativeKey.IsExtended) return FromCode(Input::KeyCode::NumpadDecimal);
        break;
    }

    if (virtualKey >= VK_NUMPAD0 && virtualKey <= VK_NUMPAD9)
    {
        return FromCode((Input::KeyCode)((u16)Input::KeyCode::Numpad0 + (virtualKey - VK_NUMPAD0)));
    }
    if (virtualKey >= VK_F1 && virtualKey <= VK_F24)
    {
        return FromCode((Input::KeyCode)((u16)Input::KeyCode::F1 + (virtualKey - VK_F1)));
    }

    switch (virtualKey)
    {
    case VK_BACK:
        return FromCode(Input::KeyCode::Backspace);
    case VK_TAB:
        return FromCode(Input::KeyCode::Tab);
    case VK_ESCAPE:
        return FromCode(Input::KeyCode::Escape);
    case VK_SPACE:
        return FromCode(Input::KeyCode::Space);
    case VK_PRIOR:
        return FromCode(Input::KeyCode::PageUp);
    case VK_NEXT:
        return FromCode(Input::KeyCode::PageDown);
    case VK_END:
        return FromCode(Input::KeyCode::End);
    case VK_HOME:
        return FromCode(Input::KeyCode::Home);
    case VK_LEFT:
        return FromCode(Input::KeyCode::ArrowLeft);
    case VK_UP:
        return FromCode(Input::KeyCode::ArrowUp);
    case VK_RIGHT:
        return FromCode(Input::KeyCode::ArrowRight);
    case VK_DOWN:
        return FromCode(Input::KeyCode::ArrowDown);
    case VK_INSERT:
        return FromCode(Input::KeyCode::Insert);
    case VK_DELETE:
        return FromCode(Input::KeyCode::Delete);
    case VK_LSHIFT:
        return FromCode(Input::KeyCode::ShiftLeft);
    case VK_RSHIFT:
        return FromCode(Input::KeyCode::ShiftRight);
    case VK_LCONTROL:
        return FromCode(Input::KeyCode::ControlLeft);
    case VK_RCONTROL:
        return FromCode(Input::KeyCode::ControlRight);
    case VK_LMENU:
        return FromCode(Input::KeyCode::AltLeft);
    case VK_RMENU:
        return FromCode(Input::KeyCode::AltRight);
    case VK_LWIN:
        return FromCode(Input::KeyCode::SuperLeft);
    case VK_RWIN:
        return FromCode(Input::KeyCode::SuperRight);
    case VK_CAPITAL:
        return FromCode(Input::KeyCode::CapsLock);
    case VK_NUMLOCK:
        return FromCode(Input::KeyCode::NumLock);
    case VK_SCROLL:
        return FromCode(Input::KeyCode::ScrollLock);
    case VK_ADD:
        return FromCode(Input::KeyCode::NumpadAdd);
    case VK_SUBTRACT:
        return FromCode(Input::KeyCode::NumpadSubtract);
    case VK_MULTIPLY:
        return FromCode(Input::KeyCode::NumpadMultiply);
    case VK_DIVIDE:
        return FromCode(Input::KeyCode::NumpadDivide);
    case VK_DECIMAL:
        return FromCode(Input::KeyCode::NumpadDecimal);
    case VK_CLEAR:
        return FromCode(Input::KeyCode::Numpad5);
    case VK_SNAPSHOT:
        return FromCode(Input::KeyCode::PrintScreen);
    case VK_PAUSE:
        return FromCode(Input::KeyCode::Pause);
    case VK_APPS:
        return FromCode(Input::KeyCode::Menu);
    }

    switch (nativeKey.VirtualKey)
    {
#ifdef VK_SEPARATOR
    case VK_SEPARATOR:
        return FromCode(Input::KeyCode::NumpadDecimal);
#endif
#ifdef VK_OEM_NEC_EQUAL
    case VK_OEM_NEC_EQUAL:
        return FromCode(Input::KeyCode::NumpadEquals);
#endif
    default:
        return {};
    }
}

Input::Internal::KeyTranslation Input::Internal::TranslateKeyDown(const NativeKey& nativeKey, u16 modifiers)
{
    KeyTranslation translation = {};
    translation.Key = TranslateKeyCode(nativeKey);
    if (IsValidKey(translation.Key)) return translation;

    TryTranslatePrintableKey(nativeKey, modifiers, &translation);
    return translation;
}

u16 Input::Internal::QueryNativeModifiers()
{
    u16 modifiers = 0;
    if (IsKeyStateDown(::GetKeyState(VK_SHIFT))) modifiers |= Input::Modifier::Shift;
    if (IsKeyStateDown(::GetKeyState(VK_CONTROL))) modifiers |= Input::Modifier::Control;
    if (IsKeyStateDown(::GetKeyState(VK_MENU))) modifiers |= Input::Modifier::Alt;
    if (IsKeyStateDown(::GetKeyState(VK_LWIN)) || IsKeyStateDown(::GetKeyState(VK_RWIN)))
    {
        modifiers |= Input::Modifier::Super;
    }
    return modifiers;
}

void Input::Internal::SetActiveKeyboardLayout(void* nativeLayout) { g_activeKeyboardLayout = (HKL)nativeLayout; }

Input::ScrollDelta Input::Internal::TranslateWheelDelta(i32 nativeDelta, bool horizontal)
{
    f32 lines = (f32)nativeDelta / (f32)WHEEL_DELTA;
    if (!horizontal) lines = -lines;
    return horizontal ? ScrollDelta{ lines, 0, ScrollUnit::Line } : ScrollDelta{ 0, lines, ScrollUnit::Line };
}

u32 Input::GetDoubleClickTimeMs() { return ::GetDoubleClickTime(); }

u32 Input::Internal::GetPlatformBindings(const PlatformBinding** outBindings)
{
    namespace Ids = Input::Internal::ActionIds;

    static constexpr PlatformBinding c_bindings[] = {
        { Ids::Copy, { Keys::Character(u'c'), Modifier::Primary } },
        { Ids::Cut, { Keys::Character(u'x'), Modifier::Primary } },
        { Ids::Paste, { Keys::Character(u'v'), Modifier::Primary } },
        { Ids::SelectAll, { Keys::Character(u'a'), Modifier::Primary } },
        { Ids::Undo, { Keys::Character(u'z'), Modifier::Primary } },
        { Ids::Redo, { Keys::Character(u'y'), Modifier::Primary } },
        { Ids::Redo, { Keys::Character(u'z'), Modifier::Primary | Modifier::Shift } },
        { Ids::DeleteWordPrevious, { Keys::Backspace, Modifier::Primary } },
        { Ids::DeleteWordNext, { Keys::Delete, Modifier::Primary } },
        { Ids::MoveWordPrevious, { Keys::ArrowLeft, Modifier::Primary }, Modifier::Shift },
        { Ids::MoveWordNext, { Keys::ArrowRight, Modifier::Primary }, Modifier::Shift },
        { Ids::MoveLineStart, { Keys::Home, 0 }, Modifier::Shift },
        { Ids::MoveLineEnd, { Keys::End, 0 }, Modifier::Shift },
        { Ids::MoveDocumentStart, { Keys::Home, Modifier::Primary }, Modifier::Shift },
        { Ids::MoveDocumentEnd, { Keys::End, Modifier::Primary }, Modifier::Shift },
        { Ids::NewTab, { Keys::Character(u't'), Modifier::Primary } },
        { Ids::CloseTab, { Keys::Character(u'w'), Modifier::Primary } },
        { Ids::NextTab, { Keys::Tab, Modifier::Primary } },
        { Ids::PreviousTab, { Keys::Tab, Modifier::Primary | Modifier::Shift } },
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

u16 Input::GetPrimaryModifier() { return Modifier::Control; }

u16 Input::GetMultiSelectModifier() { return Modifier::Control; }

const SChar* Input::GetKeyDisplayName(Key key)
{
    if (!IsValidKey(key)) return nullptr;

    if (key.IsCharacter())
    {
        // Bindings remain lowercase; only their display labels are capitalized.
        thread_local SChar result[3] = {};
        const u32 count = SChar_EncodeUtf16(UppercaseScalar(key.AsCharacter()), result);
        result[count] = 0;
        return result;
    }

    return GetKeyCodeDisplayName(key.AsKeyCode());
}

const SChar* Input::GetModifierDisplayName(u16 modifier)
{
    switch (modifier)
    {
    case Modifier::Primary:
        return S("Ctrl");
    case Modifier::Control:
        return S("Ctrl");
    case Modifier::Shift:
        return S("Shift");
    case Modifier::Alt:
        return S("Alt");
    case Modifier::Super:
        return S("Win");
    default:
        return nullptr;
    }
}

const SChar* Input::GetKeyChordSeparator() { return S("+"); }

u32 Input::GetModifierDisplayOrder(const u16** outOrder)
{
    static constexpr u16 c_order[] = {
        Modifier::Primary,
        Modifier::Control,
        Modifier::Shift,
        Modifier::Alt,
        Modifier::Super,
    };

    *outOrder = c_order;
    return sizeof(c_order) / sizeof(c_order[0]);
}

bool Input::Internal::Clipboard::SetText(const SChar* text, u32 length)
{
    if (!text || length == 0) return false;
    if (!::OpenClipboard(nullptr)) return false;

    ::EmptyClipboard();

    SIZE_T byteSize = ((SIZE_T)length + 1) * sizeof(SChar);
    HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, byteSize);
    if (!memory)
    {
        ::CloseClipboard();
        return false;
    }

    SChar* dest = (SChar*)::GlobalLock(memory);
    if (!dest)
    {
        ::GlobalFree(memory);
        ::CloseClipboard();
        return false;
    }

    memcpy(dest, text, (SIZE_T)length * sizeof(SChar));
    dest[length] = L'\0';
    ::GlobalUnlock(memory);

    // SetClipboardData transfers ownership on success; on failure we still own it.
    if (!::SetClipboardData(CF_UNICODETEXT, memory))
    {
        ::GlobalFree(memory);
        ::CloseClipboard();
        return false;
    }

    ::CloseClipboard();
    return true;
}

SChar* Input::Internal::Clipboard::GetText(SArena* arena, u32* outLength)
{
    if (outLength) *outLength = 0;
    if (!arena) return nullptr;
    if (!::OpenClipboard(nullptr)) return nullptr;

    HANDLE data = ::GetClipboardData(CF_UNICODETEXT);
    if (!data)
    {
        ::CloseClipboard();
        return nullptr;
    }

    const SChar* clipboardText = (const SChar*)::GlobalLock(data);
    if (!clipboardText)
    {
        ::CloseClipboard();
        return nullptr;
    }

    u32 length = SStr_Length(clipboardText);
    SChar* result = nullptr;

    if (length > 0)
    {
        result = (SChar*)SArena_Alloc(arena, ((u64)length + 1) * sizeof(SChar), alignof(SChar));

        // Verbatim: only the consumer knows whether newlines and control characters are content
        // or noise - see TextEditCore's NormalizeNewlines.
        SStr_CopyRaw(result, clipboardText, length);
        result[length] = L'\0';
        if (outLength) *outLength = length;
    }

    ::GlobalUnlock(data);
    ::CloseClipboard();
    return result;
}
