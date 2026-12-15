#pragma once
#include "loopui/host/app.h"

namespace Automation
{
    constexpr int DisabledExitCode = 78;
    constexpr u32 ProtocolVersion = 2;

    int RunApp(Host::Config (*makeConfig)(), u32 argumentCount, const SChar* const* arguments);
}
