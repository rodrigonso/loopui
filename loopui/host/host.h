#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/host/app.h"
#include "loopui/platform/input/input.h"

namespace Host
{
    int RunWindow(const Config& config);
    int RunHeadless(const Config& config);

    void RequestShutdown();

    enum class AutomationActivity : u8 { Idle, Acting, Yielding, Observing };

    struct AutomationState
    {
        bool Authorized = false;
        bool Connected = false;
        AutomationActivity Activity = AutomationActivity::Idle;
        bool HasPointer = false;
        Point32 PointerPosition = {}; // Last driver position in logical window pixels.
        u32 PointerButtons = 0;

        bool IsPointerDown(Input::PointerButton button) const
        {
            return button < Input::PointerButton::Count && (PointerButtons & (1u << (u8)button)) != 0;
        }
    };

    // Frame thread only. Offscreen launches and windows without a live grant return an empty state.
    AutomationState GetAutomationState();
    // Minimum spacing between live input actions in this window. Zero (the default) disables pacing.
    void SetAutomationActionDelay(u32 milliseconds);
    void RevokeAutomation();

    void SetAppData(void* data);
    void* GetAppData();
    template <typename T> T* GetAppData() { return static_cast<T*>(GetAppData()); }

    // Returns the native OS window handle (HWND on Windows, NSWindow* on macOS),
    // or nullptr when running headless or under the offscreen harness.
    void* GetNativeWindowHandle();
}
