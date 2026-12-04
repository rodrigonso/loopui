#include "loopui/pch_platform.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/platform/input/win32/win32_input_internal.h"
#include "loopui/core/types/arena.h"

namespace
{
    HKL g_activeKeyboardLayout = nullptr;

    HKL GetActiveKeyboardLayout() { return g_activeKeyboardLayout ? g_activeKeyboardLayout : ::GetKeyboardLayout(0); }

    bool IsKeyStateDown(SHORT state) { return (state & 0x8000) != 0; }

    UINT ResolveVirtualKey(const Input::Internal::NativeKey& nativeKey)
    {
        UINT scanCode = nativeKey.ScanCode;
        if (nativeKey.IsExtended) scanCode |= 0xE000u;
        const UINT resolved = ::MapVirtualKeyW(scanCode, MAPVK_VSC_TO_VK_EX);
        return resolved != 0 ? resolved : nativeKey.VirtualKey;
    }

    constexpr Input::KeyCode LookupVirtualKey(UINT vk)
    {
        using Input::KeyCode;
        switch (vk)
        {
        case VK_BACK:      return KeyCode::Backspace;
        case VK_TAB:       return KeyCode::Tab;
        case VK_ESCAPE:    return KeyCode::Escape;
        case VK_SPACE:     return KeyCode::Space;
        case VK_PRIOR:     return KeyCode::PageUp;
        case VK_NEXT:      return KeyCode::PageDown;
        case VK_END:       return KeyCode::End;
        case VK_HOME:      return KeyCode::Home;
        case VK_LEFT:      return KeyCode::ArrowLeft;
        case VK_UP:        return KeyCode::ArrowUp;
        case VK_RIGHT:     return KeyCode::ArrowRight;
        case VK_DOWN:      return KeyCode::ArrowDown;
        case VK_INSERT:    return KeyCode::Insert;
        case VK_DELETE:    return KeyCode::Delete;
        case VK_LSHIFT:    return KeyCode::ShiftLeft;
        case VK_RSHIFT:    return KeyCode::ShiftRight;
        case VK_LCONTROL:  return KeyCode::ControlLeft;
        case VK_RCONTROL:  return KeyCode::ControlRight;
        case VK_LMENU:     return KeyCode::AltLeft;
        case VK_RMENU:     return KeyCode::AltRight;
        case VK_LWIN:      return KeyCode::SuperLeft;
        case VK_RWIN:      return KeyCode::SuperRight;
        case VK_CAPITAL:   return KeyCode::CapsLock;
        case VK_NUMLOCK:   return KeyCode::NumLock;
        case VK_SCROLL:    return KeyCode::ScrollLock;
        case VK_ADD:       return KeyCode::NumpadAdd;
        case VK_SUBTRACT:  return KeyCode::NumpadSubtract;
        case VK_MULTIPLY:  return KeyCode::NumpadMultiply;
        case VK_DIVIDE:    return KeyCode::NumpadDivide;
        case VK_DECIMAL:   return KeyCode::NumpadDecimal;
        case VK_CLEAR:     return KeyCode::Numpad5;
        case VK_SNAPSHOT:  return KeyCode::PrintScreen;
        case VK_PAUSE:     return KeyCode::Pause;
        case VK_APPS:      return KeyCode::Menu;
        default:           return KeyCode::None;
        }
    }

    const SChar* GetKeyCodeDisplayName(Input::KeyCode code)
    {
        if (const SChar* common = Input::Internal::GetCommonKeyCodeDisplayName(code)) return common;
        if (code >= Input::KeyCode::Numpad0 && code <= Input::KeyCode::Numpad9)
        {
            static constexpr const SChar* c_numpadDigits[10] = {
                S("Num0"), S("Num1"), S("Num2"), S("Num3"), S("Num4"),
                S("Num5"), S("Num6"), S("Num7"), S("Num8"), S("Num9"),
            };
            return c_numpadDigits[(u16)code - (u16)Input::KeyCode::Numpad0];
        }
        switch (code)
        {
        case Input::KeyCode::Backspace:      return S("Backspace");
        case Input::KeyCode::Tab:            return S("Tab");
        case Input::KeyCode::Enter:          return S("Enter");
        case Input::KeyCode::Escape:         return S("Esc");
        case Input::KeyCode::PageUp:         return S("PgUp");
        case Input::KeyCode::PageDown:       return S("PgDn");
        case Input::KeyCode::End:            return S("End");
        case Input::KeyCode::Home:           return S("Home");
        case Input::KeyCode::ArrowLeft:      return S("Left");
        case Input::KeyCode::ArrowUp:        return S("Up");
        case Input::KeyCode::ArrowRight:     return S("Right");
        case Input::KeyCode::ArrowDown:      return S("Down");
        case Input::KeyCode::Insert:         return S("Ins");
        case Input::KeyCode::Delete:         return S("Del");
        case Input::KeyCode::ShiftLeft:      return S("LShift");
        case Input::KeyCode::ShiftRight:     return S("RShift");
        case Input::KeyCode::ControlLeft:    return S("LCtrl");
        case Input::KeyCode::ControlRight:   return S("RCtrl");
        case Input::KeyCode::AltLeft:        return S("LAlt");
        case Input::KeyCode::AltRight:       return S("RAlt");
        case Input::KeyCode::SuperLeft:      return S("LWin");
        case Input::KeyCode::SuperRight:     return S("RWin");
        case Input::KeyCode::NumpadAdd:      return S("Num+");
        case Input::KeyCode::NumpadSubtract: return S("Num-");
        case Input::KeyCode::NumpadMultiply: return S("Num*");
        case Input::KeyCode::NumpadDivide:   return S("Num/");
        case Input::KeyCode::NumpadDecimal:  return S("Num.");
        case Input::KeyCode::NumpadEquals:   return S("Num=");
        case Input::KeyCode::NumpadEnter:    return S("Num Enter");
        default:                             return nullptr;
        }
    }
}

Input::Key Input::Internal::TranslateKeyCode(const NativeKey& nativeKey)
{
    const UINT virtualKey = ResolveVirtualKey(nativeKey);

    switch (nativeKey.VirtualKey)
    {
    case VK_SHIFT:
        return Key::FromCode(::MapVirtualKeyW(nativeKey.ScanCode, MAPVK_VSC_TO_VK_EX) == VK_RSHIFT ? KeyCode::ShiftRight : KeyCode::ShiftLeft);
    case VK_CONTROL:
        return Key::FromCode(nativeKey.IsExtended ? KeyCode::ControlRight : KeyCode::ControlLeft);
    case VK_MENU:
        return Key::FromCode(nativeKey.IsExtended ? KeyCode::AltRight : KeyCode::AltLeft);
    case VK_RETURN:
        return Key::FromCode(nativeKey.IsExtended ? KeyCode::NumpadEnter : KeyCode::Enter);
    case VK_CLEAR:
        if (!nativeKey.IsExtended) return Key::FromCode(KeyCode::Numpad5);
        break;
    }

    if (nativeKey.VirtualKey >= VK_NUMPAD0 && nativeKey.VirtualKey <= VK_NUMPAD9)
        return Key::FromCode((KeyCode)((u16)KeyCode::Numpad0 + (nativeKey.VirtualKey - VK_NUMPAD0)));
    if (nativeKey.VirtualKey == VK_DECIMAL) return Key::FromCode(KeyCode::NumpadDecimal);
    if (virtualKey >= VK_F1 && virtualKey <= VK_F24)
        return Key::FromCode((KeyCode)((u16)KeyCode::F1 + (virtualKey - VK_F1)));

    if (const KeyCode mapped = LookupVirtualKey(virtualKey); mapped != KeyCode::None) return Key::FromCode(mapped);

#ifdef VK_SEPARATOR
    if (nativeKey.VirtualKey == VK_SEPARATOR) return Key::FromCode(KeyCode::NumpadDecimal);
#endif
#ifdef VK_OEM_NEC_EQUAL
    if (nativeKey.VirtualKey == VK_OEM_NEC_EQUAL) return Key::FromCode(KeyCode::NumpadEquals);
#endif
    return {};
}

Input::Key Input::Internal::TranslateKeyDown(const NativeKey& nativeKey)
{
    if (const Key codeKey = TranslateKeyCode(nativeKey); IsValidKey(codeKey)) return codeKey;

    // Top-row digits always report '0'..'9' so Ctrl+1..9 works unshifted on AZERTY and non-Latin layouts.
    if (nativeKey.VirtualKey >= '0' && nativeKey.VirtualKey <= '9')
        return Keys::Character((u32)nativeKey.VirtualKey);

    const UINT ch = ::MapVirtualKeyExW(nativeKey.VirtualKey, MAPVK_VK_TO_CHAR, GetActiveKeyboardLayout()) & 0xFFFFu;
    if ((ch >= 0x20 && ch < 0x7F) || (ch >= 0xA0 && ch <= 0xFF))
        return Keys::Character(LowercaseChar(ch));

    // Non-Latin layouts (Cyrillic, Greek, Arabic, CJK) fall back to the Latin letter on that virtual key.
    if (nativeKey.VirtualKey >= 'A' && nativeKey.VirtualKey <= 'Z')
        return Keys::Character((u32)(nativeKey.VirtualKey + ('a' - 'A')));

    return {};
}

u16 Input::Internal::QueryNativeModifiers()
{
    u16 modifiers = 0;
    if (IsKeyStateDown(::GetKeyState(VK_SHIFT))) modifiers |= Modifier::Shift;
    if (IsKeyStateDown(::GetKeyState(VK_CONTROL))) modifiers |= Modifier::Control;
    if (IsKeyStateDown(::GetKeyState(VK_MENU))) modifiers |= Modifier::Alt;
    if (IsKeyStateDown(::GetKeyState(VK_LWIN)) || IsKeyStateDown(::GetKeyState(VK_RWIN))) modifiers |= Modifier::Super;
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

u16 Input::GetPrimaryModifier() { return Modifier::Control; }

u16 Input::GetMultiSelectModifier() { return Modifier::Control; }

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
    return GetKeyCodeDisplayName(key.AsKeyCode());
}

const SChar* Input::GetModifierDisplayName(u16 modifier)
{
    switch (modifier)
    {
    case Modifier::Primary:
    case Modifier::Control: return S("Ctrl");
    case Modifier::Shift:   return S("Shift");
    case Modifier::Alt:     return S("Alt");
    case Modifier::Super:   return S("Win");
    default:                return nullptr;
    }
}

const SChar* Input::GetKeyChordSeparator() { return S("+"); }

u32 Input::GetModifierDisplayOrder(const u16** outOrder)
{
    static constexpr u16 c_order[] = { Modifier::Primary, Modifier::Control, Modifier::Shift, Modifier::Alt, Modifier::Super };
    *outOrder = c_order;
    return (u32)(sizeof(c_order) / sizeof(c_order[0]));
}

bool Input::Internal::Clipboard::SetText(const SChar* text, u32 length)
{
    if (!text || length == 0 || !::OpenClipboard(nullptr)) return false;
    ::EmptyClipboard();

    HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, ((SIZE_T)length + 1) * sizeof(SChar));
    SChar* dest = memory ? (SChar*)::GlobalLock(memory) : nullptr;
    if (!dest)
    {
        if (memory) ::GlobalFree(memory);
        ::CloseClipboard();
        return false;
    }

    memcpy(dest, text, (SIZE_T)length * sizeof(SChar));
    dest[length] = L'\0';
    ::GlobalUnlock(memory);

    const bool ok = ::SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
    if (!ok) ::GlobalFree(memory);
    ::CloseClipboard();
    return ok;
}

SChar* Input::Internal::Clipboard::GetText(SArena* arena, u32* outLength)
{
    if (outLength) *outLength = 0;
    if (!arena || !::OpenClipboard(nullptr)) return nullptr;

    HANDLE data = ::GetClipboardData(CF_UNICODETEXT);
    const SChar* clipboardText = data ? (const SChar*)::GlobalLock(data) : nullptr;
    SChar* result = nullptr;
    if (clipboardText)
    {
        const u32 length = SStr_Length(clipboardText);
        if (length > 0)
        {
            result = (SChar*)SArena_Alloc(arena, ((u64)length + 1) * sizeof(SChar), alignof(SChar));
            SStr_CopyRaw(result, clipboardText, length);
            result[length] = L'\0';
            if (outLength) *outLength = length;
        }
        ::GlobalUnlock(data);
    }
    ::CloseClipboard();
    return result;
}
