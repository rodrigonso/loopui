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
        const SChar* Executable = nullptr;
    };

    struct AutomationState
    {
        bool Authorized = false;
        bool Connected = false;
        AutomationActivity Activity = AutomationActivity::Idle;
        bool HasPointer = false;
        Physical::Point PointerPosition = {};
        u32 PointerButtons = 0;
        AutomationRequest PendingRequest = {};

        bool IsPointerDown(Input::PointerButton button) const
        {
            return button < Input::PointerButton::Count && (PointerButtons & (1u << (u8)button)) != 0;
        }
    };

    AutomationState GetAutomationState();
    void SetAutomationPermissionMode(AutomationPermissionMode mode);
    bool RespondToAutomationRequest(u64 requestId, bool allow);
    void SetAutomationActionDelay(u32 milliseconds);
    void RevokeAutomation();

    void SetAppData(void* data);
    void* GetAppData();
    template <typename T> T* GetAppData() { return static_cast<T*>(GetAppData()); }

    void* GetNativeWindowHandle();
}
