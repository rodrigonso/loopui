#include "loopui/pch_platform.h"
#include "loopui/platform/input/input_internal.h"

namespace Input
{
    namespace
    {
        constexpr const SChar* c_fKeyStableNames[24] = {
            S("f1"),  S("f2"),  S("f3"),  S("f4"),  S("f5"),  S("f6"),  S("f7"),  S("f8"),
            S("f9"),  S("f10"), S("f11"), S("f12"), S("f13"), S("f14"), S("f15"), S("f16"),
            S("f17"), S("f18"), S("f19"), S("f20"), S("f21"), S("f22"), S("f23"), S("f24"),
        };

        constexpr const SChar* c_fKeyDisplayNames[24] = {
            S("F1"),  S("F2"),  S("F3"),  S("F4"),  S("F5"),  S("F6"),  S("F7"),  S("F8"),
            S("F9"),  S("F10"), S("F11"), S("F12"), S("F13"), S("F14"), S("F15"), S("F16"),
            S("F17"), S("F18"), S("F19"), S("F20"), S("F21"), S("F22"), S("F23"), S("F24"),
        };

        constexpr const SChar* c_numpadDigitStableNames[10] = {
            S("numpad-0"), S("numpad-1"), S("numpad-2"), S("numpad-3"), S("numpad-4"),
            S("numpad-5"), S("numpad-6"), S("numpad-7"), S("numpad-8"), S("numpad-9"),
        };

        const SChar* GetCommonKeyCodeDisplayName(KeyCode code)
        {
            if (code >= KeyCode::F1 && code <= KeyCode::F24)
            {
                return c_fKeyDisplayNames[(u16)code - (u16)KeyCode::F1];
            }
            switch (code)
            {
            case KeyCode::Space:       return S("Space");
            case KeyCode::CapsLock:    return S("Caps Lock");
            case KeyCode::NumLock:     return S("Num Lock");
            case KeyCode::ScrollLock:  return S("Scroll Lock");
            case KeyCode::PrintScreen: return S("Print Screen");
            case KeyCode::Pause:       return S("Pause");
            case KeyCode::Menu:        return S("Menu");
            default:                   return nullptr;
            }
        }
    }

    bool Internal::Gestures::Track(const Event& event)
    {
        switch (event.Kind)
        {
        case EventKind::None: return false;
        case EventKind::MouseMove: return Buttons != 0;
        case EventKind::PointerDown: Buttons |= 1u << (u8)event.PointerButton; break;
        case EventKind::PointerUp: Buttons &= ~(1u << (u8)event.PointerButton); break;
        case EventKind::TouchDown: ++Contacts; break;
        case EventKind::TouchUp:
        case EventKind::TouchCancel: if (Contacts) --Contacts; break;
        case EventKind::Key:
            if (event.KeyPhase == KeyPhase::Press) ++Keys;
            else if (event.KeyPhase == KeyPhase::Release && Keys) --Keys;
            break;
        case EventKind::Scroll:
        case EventKind::Magnify:
        {
            bool& active = event.Kind == EventKind::Scroll ? Scrolling : Magnifying;
            if (event.GesturePhase != GesturePhase::None)
                active = event.GesturePhase != GesturePhase::Ended && event.GesturePhase != GesturePhase::Cancelled;
            break;
        }
        case EventKind::DropEnter: Dropping = true; break;
        case EventKind::DropLeave:
        case EventKind::Drop: Dropping = false; break;
        case EventKind::InputReset: *this = {}; break;
        case EventKind::TouchMove:
        case EventKind::Text:
        case EventKind::DropMove: break;
        }
        return true;
    }

    const SChar* GetKeyDisplayName(Key key)
    {
        if (!IsValidKey(key)) return nullptr;
        if (key.IsCharacter())
        {
            thread_local SChar result[3] = {};
            const u32 count = SChar_EncodeUtf16(UppercaseChar(key.AsCharacter()), result);
            result[count] = 0;
            return result;
        }
        const KeyCode code = key.AsKeyCode();
        if (const SChar* common = GetCommonKeyCodeDisplayName(code)) return common;
        return Internal::GetPlatformKeyCodeDisplayName(code);
    }

    bool IsTextKey(Key key, u16 modifiers)
    {
        if ((modifiers & ~Modifier::Shift) != 0) return false;
        return key.IsCharacter() || Internal::KeyCodeCharacter(key.AsKeyCode()) != 0;
    }

    const SChar* GetKeyCodeStableName(KeyCode code)
    {
        if (code >= KeyCode::Numpad0 && code <= KeyCode::Numpad9)
        {
            return c_numpadDigitStableNames[(u16)code - (u16)KeyCode::Numpad0];
        }
        if (code >= KeyCode::F1 && code <= KeyCode::F24)
        {
            return c_fKeyStableNames[(u16)code - (u16)KeyCode::F1];
        }
        switch (code)
        {
        case KeyCode::Backspace:      return S("backspace");
        case KeyCode::Tab:            return S("tab");
        case KeyCode::Enter:          return S("enter");
        case KeyCode::Escape:         return S("escape");
        case KeyCode::Space:          return S("space");
        case KeyCode::PageUp:         return S("page-up");
        case KeyCode::PageDown:       return S("page-down");
        case KeyCode::End:            return S("end");
        case KeyCode::Home:           return S("home");
        case KeyCode::ArrowLeft:      return S("arrow-left");
        case KeyCode::ArrowUp:        return S("arrow-up");
        case KeyCode::ArrowRight:     return S("arrow-right");
        case KeyCode::ArrowDown:      return S("arrow-down");
        case KeyCode::Insert:         return S("insert");
        case KeyCode::Delete:         return S("delete");
        case KeyCode::ShiftLeft:      return S("shift-left");
        case KeyCode::ShiftRight:     return S("shift-right");
        case KeyCode::ControlLeft:    return S("control-left");
        case KeyCode::ControlRight:   return S("control-right");
        case KeyCode::AltLeft:        return S("alt-left");
        case KeyCode::AltRight:       return S("alt-right");
        case KeyCode::SuperLeft:      return S("super-left");
        case KeyCode::SuperRight:     return S("super-right");
        case KeyCode::CapsLock:       return S("caps-lock");
        case KeyCode::NumLock:        return S("num-lock");
        case KeyCode::ScrollLock:     return S("scroll-lock");
        case KeyCode::NumpadAdd:      return S("numpad-add");
        case KeyCode::NumpadSubtract: return S("numpad-subtract");
        case KeyCode::NumpadMultiply: return S("numpad-multiply");
        case KeyCode::NumpadDivide:   return S("numpad-divide");
        case KeyCode::NumpadDecimal:  return S("numpad-decimal");
        case KeyCode::NumpadEquals:   return S("numpad-equals");
        case KeyCode::NumpadEnter:    return S("numpad-enter");
        case KeyCode::PrintScreen:    return S("print-screen");
        case KeyCode::Pause:          return S("pause");
        case KeyCode::Menu:           return S("menu");
        default:                      return nullptr;
        }
    }

    bool ParseKeyCodeStableName(const SChar* name, KeyCode* outCode)
    {
        if (!name || !outCode) return false;
        for (u16 i = 1; i < (u16)KeyCode::Count; i++)
        {
            const KeyCode code = (KeyCode)i;
            const SChar* stableName = GetKeyCodeStableName(code);
            if (stableName && SStr_Compare(stableName, name) == 0)
            {
                *outCode = code;
                return true;
            }
        }
        return false;
    }
}
