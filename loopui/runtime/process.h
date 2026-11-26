#pragma once
#include "loopui/core/types/schar.h"

namespace Runtime
{
    struct ProcessDesc
    {
        const SChar* AppName = LOOPUI_S("App");
        const SChar* LogName = nullptr;
        const SChar* LogDirectory = nullptr;
        bool Graphics = true;
    };

    void InitializeProcess(const ProcessDesc& desc);

    bool ResolveAppDataDirectory(const SChar* appName, const SChar* configured, SChar* outPath, u32 capacity);
    void BeginProcessShutdown();
    void ShutdownProcess();
}
