#include "loopui/pch.h"
#include "loopui/core/compiler.h"
#include "loopui/runtime/app.h"
#include "loopui/runtime/hosts.h"

// The program entry point — a bootstrap, not a backend.
//
// Every backend in LoopUI implements a portable declaration and is called by portable code.
// This does the opposite: it implements nothing, and the C runtime calls it so that it can call
// up into a host. That inverted direction is why it lives here rather than under
// platform/.
//
// The platform difference is one function signature, so it is expressed with #if rather than a
// backend directory — the same treatment core/time.cpp gives localtime_s/localtime_r.
// Everything below the signature is identical on every platform.
//
// Compiled as its own LoopUIEntry target so the entry symbol lands in each application's link
// rather than inside LoopUI.lib. LoopUIHeadlessEntry compiles it again with
// LOOPUI_HEADLESS_ENTRY for apps declared with loopui_add_app(... HEADLESS).

namespace
{
    int RunApp()
    {
#if LOOPUI_HEADLESS_ENTRY
        return Runtime::RunHeadless(Runtime::MakeAppConfig());
#else
        return Runtime::RunWindow(Runtime::MakeAppConfig());
#endif
    }
}

#if S_PLATFORM_WINDOWS

#include "loopui/win32.h"

// hInstance is deliberately unused: the windowing backend calls GetModuleHandleW(nullptr),
// which returns the same handle for an .exe, so no native handle needs laundering through
// Runtime::Config and the portable windowing contract to reach it.
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return RunApp(); }

#elif S_PLATFORM_MACOS

int main(int, char**) { return RunApp(); }

#else
#error "LoopUI needs a program entry point for this platform."
#endif
