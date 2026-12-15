#include "loopui/pch.h"
#include "loopui/core/compiler.h"
#include "loopui/automation/app_internal.h"
#include "loopui/host/app.h"
#include "loopui/host/host.h"

namespace
{
    int RunApp(u32 argumentCount, const SChar* const* arguments)
    {
#if defined(LOOPUI_HEADLESS_ENTRY) && LOOPUI_HEADLESS_ENTRY
        (void)argumentCount;
        (void)arguments;
        return Host::RunHeadless(Host::MakeAppConfig());
#elif defined(LOOPUI_HOT_RELOAD)
        return Automation::RunApp(nullptr, argumentCount, arguments);
#else
        return Automation::RunApp(Host::MakeAppConfig, argumentCount, arguments);
#endif
    }
}

#if S_PLATFORM_WINDOWS

#include "loopui/win32.h"
#include <stdlib.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    return RunApp((u32)__argc, reinterpret_cast<const SChar* const*>(__wargv));
}

#elif S_PLATFORM_MACOS

#include <string.h>

int main(int argc, char** argv)
{
    SArena* arena = SArena_Create({ .Name = "arguments" });
    auto** arguments = SArena_PushArrayRaw<const SChar*>(arena, (size_t)argc);
    for (int i = 0; i < argc; ++i)
    {
        const u32 length = (u32)strlen(argv[i]);
        const u32 units = SStr_FromUtf8(argv[i], length, nullptr, 0);
        auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)units + 1);
        SStr_FromUtf8(argv[i], length, copy, units);
        copy[units] = 0;
        arguments[i] = copy;
    }
    const int result = RunApp((u32)argc, arguments);
    SArena_Release(arena);
    return result;
}

#else
#error "LoopUI needs a program entry point for this platform."
#endif
