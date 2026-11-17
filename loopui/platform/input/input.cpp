#include "loopui/pch_platform.h"
#include "loopui/platform/input/input_internal.h"

namespace Input
{
    bool IsTextKey(Key key, u16 modifiers, u16 consumedModifiers)
    {
        if (!key.IsCharacter()) return false;
        const u16 remaining = (u16)(modifiers & ~consumedModifiers);
        return (remaining & ~Modifier::Shift) == 0;
    }

    const SChar* GetKeyCodeStableName(KeyCode code)
    {
        switch (code)
        {
        case KeyCode::Backspace:
            return S("backspace");
        case KeyCode::Tab:
            return S("tab");
        case KeyCode::Enter:
            return S("enter");
        case KeyCode::Escape:
            return S("escape");
        case KeyCode::Space:
            return S("space");
        case KeyCode::PageUp:
            return S("page-up");
        case KeyCode::PageDown:
            return S("page-down");
        case KeyCode::End:
            return S("end");
        case KeyCode::Home:
            return S("home");
        case KeyCode::ArrowLeft:
            return S("arrow-left");
        case KeyCode::ArrowUp:
            return S("arrow-up");
        case KeyCode::ArrowRight:
            return S("arrow-right");
        case KeyCode::ArrowDown:
            return S("arrow-down");
        case KeyCode::Insert:
            return S("insert");
        case KeyCode::Delete:
            return S("delete");
        case KeyCode::ShiftLeft:
            return S("shift-left");
        case KeyCode::ShiftRight:
            return S("shift-right");
        case KeyCode::ControlLeft:
            return S("control-left");
        case KeyCode::ControlRight:
            return S("control-right");
        case KeyCode::AltLeft:
            return S("alt-left");
        case KeyCode::AltRight:
            return S("alt-right");
        case KeyCode::SuperLeft:
            return S("super-left");
        case KeyCode::SuperRight:
            return S("super-right");
        case KeyCode::CapsLock:
            return S("caps-lock");
        case KeyCode::NumLock:
            return S("num-lock");
        case KeyCode::ScrollLock:
            return S("scroll-lock");
        case KeyCode::Numpad0:
            return S("numpad-0");
        case KeyCode::Numpad1:
            return S("numpad-1");
        case KeyCode::Numpad2:
            return S("numpad-2");
        case KeyCode::Numpad3:
            return S("numpad-3");
        case KeyCode::Numpad4:
            return S("numpad-4");
        case KeyCode::Numpad5:
            return S("numpad-5");
        case KeyCode::Numpad6:
            return S("numpad-6");
        case KeyCode::Numpad7:
            return S("numpad-7");
        case KeyCode::Numpad8:
            return S("numpad-8");
        case KeyCode::Numpad9:
            return S("numpad-9");
        case KeyCode::NumpadAdd:
            return S("numpad-add");
        case KeyCode::NumpadSubtract:
            return S("numpad-subtract");
        case KeyCode::NumpadMultiply:
            return S("numpad-multiply");
        case KeyCode::NumpadDivide:
            return S("numpad-divide");
        case KeyCode::NumpadDecimal:
            return S("numpad-decimal");
        case KeyCode::NumpadEquals:
            return S("numpad-equals");
        case KeyCode::NumpadEnter:
            return S("numpad-enter");
        case KeyCode::F1:
            return S("f1");
        case KeyCode::F2:
            return S("f2");
        case KeyCode::F3:
            return S("f3");
        case KeyCode::F4:
            return S("f4");
        case KeyCode::F5:
            return S("f5");
        case KeyCode::F6:
            return S("f6");
        case KeyCode::F7:
            return S("f7");
        case KeyCode::F8:
            return S("f8");
        case KeyCode::F9:
            return S("f9");
        case KeyCode::F10:
            return S("f10");
        case KeyCode::F11:
            return S("f11");
        case KeyCode::F12:
            return S("f12");
        case KeyCode::F13:
            return S("f13");
        case KeyCode::F14:
            return S("f14");
        case KeyCode::F15:
            return S("f15");
        case KeyCode::F16:
            return S("f16");
        case KeyCode::F17:
            return S("f17");
        case KeyCode::F18:
            return S("f18");
        case KeyCode::F19:
            return S("f19");
        case KeyCode::F20:
            return S("f20");
        case KeyCode::F21:
            return S("f21");
        case KeyCode::F22:
            return S("f22");
        case KeyCode::F23:
            return S("f23");
        case KeyCode::F24:
            return S("f24");
        case KeyCode::PrintScreen:
            return S("print-screen");
        case KeyCode::Pause:
            return S("pause");
        case KeyCode::Menu:
            return S("menu");
        default:
            return nullptr;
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
