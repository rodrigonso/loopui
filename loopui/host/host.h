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
    enum class AutomationPermissionMode : u8 { Deny, AppPrompt, Allow };

    struct AutomationRequest
    {
        u64 Id = 0;
        u64 ProcessId = 0;
        const SChar* Executable = nullptr; // Borrowed while this request is pending.
    };

    struct AutomationState
    {
        bool Authorized = false;
        bool Connected = false;
        AutomationActivity Activity = AutomationActivity::Idle;
        bool HasPointer = false;
        Point32 PointerPosition = {}; // Last driver position in logical window pixels.
        u32 PointerButtons = 0;
        AutomationRequest PendingRequest = {};

        bool IsPointerDown(Input::PointerButton button) const
        {
            return button < Input::PointerButton::Count && (PointerButtons & (1u << (u8)button)) != 0;
        }
    };

    // Frame thread only. A pending request is not an authorization.
    AutomationState GetAutomationState();
    // New requests are denied by default. Allow grants control without asking.
    void SetAutomationPermissionMode(AutomationPermissionMode mode);
    // In AppPrompt mode, only the first answer for the current request is accepted.
    bool RespondToAutomationRequest(u64 requestId, bool allow);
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
