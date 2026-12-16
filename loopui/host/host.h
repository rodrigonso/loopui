#pragma once
#include "loopui/host/app.h"

namespace Host
{
    int RunWindow(const Config& config);
    int RunHeadless(const Config& config);

    void RequestShutdown();
    void RevokeAutomation();

    void SetAppData(void* data);
    void* GetAppData();
    template <typename T> T* GetAppData() { return static_cast<T*>(GetAppData()); }

    // Returns the native OS window handle (HWND on Windows, NSWindow* on macOS),
    // or nullptr when running headless or under the offscreen harness.
    void* GetNativeWindowHandle();
}
