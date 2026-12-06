#include "loopui/pch.h"
#include "loopui/core/compiler.h"
#include "loopui/host/app.h"
#include "loopui/host/hosts.h"

namespace
{
    int RunApp()
    {
#if defined(LOOPUI_HEADLESS_ENTRY) && LOOPUI_HEADLESS_ENTRY
        return Host::RunHeadless(Host::MakeAppConfig());
#else
        return Host::RunWindow(Host::MakeAppConfig());
#endif
    }
}

#if S_PLATFORM_WINDOWS

#include "loopui/win32.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return RunApp(); }

#elif S_PLATFORM_MACOS

int main(int, char**) { return RunApp(); }

#else
#error "LoopUI needs a program entry point for this platform."
#endif
