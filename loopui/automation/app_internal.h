#pragma once
#include "loopui/host/app.h"

namespace Automation
{
    constexpr int DisabledExitCode = 78;

    int RunApp(Host::Config (*makeConfig)(), u32 argumentCount, const SChar* const* arguments);
}
