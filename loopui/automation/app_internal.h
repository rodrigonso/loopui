#pragma once
#include "loopui/host/app.h"

namespace Automation
{
    constexpr int DisabledExitCode = 78;
    constexpr u32 ProtocolVersion = 2;
    constexpr u32 MaxRequestBytes = 65536;

    template <size_t N> void WindowEndpoint(SChar (&out)[N], u64 pid)
    {
        SStr_Format(out, LOOPUI_S("loopui-attach-%llu"), (unsigned long long)pid);
    }

    template <size_t N> void WindowRegistrationName(SChar (&out)[N], u64 pid)
    {
        SStr_Format(out, LOOPUI_S("%llu.json"), (unsigned long long)pid);
    }

    bool WindowDirectory(SChar* path, u32 capacity);
    int RunOffscreen(Host::Config (*makeConfig)(), u32 count, const SChar* const* arguments);
    int RunAttachable(const Host::Config& config);
    int RunHotWindow(int (*run)(const Host::Config&));
}
