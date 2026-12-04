#pragma once
#include "loopui/platform/input/input.h"

namespace Input::Internal
{
    struct NativeKey
    {
        u16 VirtualKey = 0;
        u16 ScanCode = 0;
        bool IsExtended = false;
    };

    Key TranslateKeyCode(const NativeKey& nativeKey);
    Key TranslateKeyDown(const NativeKey& nativeKey);
    u16 QueryNativeModifiers();
    void SetActiveKeyboardLayout(void* nativeLayout);
    ScrollDelta TranslateWheelDelta(i32 nativeDelta, bool horizontal);
}
