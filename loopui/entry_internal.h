#pragma once
#include "loopui/automation/app_internal.h"
#include "loopui/host/host.h"

namespace Entry
{
    inline int RunInWindow(const Host::Config& config)
    {
        if (config.Automation == Host::AutomationMode::Attach) return Automation::RunAttachable(config);
        return Host::RunWindow(config);
    }

    inline int Run(Host::Config (*makeConfig)(), u32 count, const SChar* const* arguments)
    {
        if (count >= 2 && !SStr_Compare(arguments[1], LOOPUI_S("--harness")))
            return Automation::RunOffscreen(makeConfig, count - 2, arguments + 2);
        return makeConfig ? RunInWindow(makeConfig()) : Automation::RunHotWindow(RunInWindow);
    }
}
