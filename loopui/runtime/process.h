#pragma once
#include "loopui/core/types/schar.h"

// Services one process shares between every context it runs: logging, background tasks,
// HTTP, image decoding and, when it draws, the GPU and text system.
//
// Hosts that own a whole program (the window and headless hosts) initialize the process
// themselves. A program that drives offscreen hosts, such as a test runner or the automation
// harness, initializes it once before creating any.
namespace Runtime
{
    struct ProcessDesc
    {
        const SChar* AppName = S("App");
        // Log file prefix; defaults to AppName.
        const SChar* LogName = nullptr;
        // Where the log file goes. Null logs to the platform's debug output only.
        const SChar* LogDirectory = nullptr;
        // Brings up the renderer. A process that never draws leaves it off and never loads the
        // graphics stack.
        bool Graphics = true;
    };

    void InitializeProcess(const ProcessDesc& desc);

    // Where an app keeps its data: the configured directory, created if missing, or the
    // platform's app-data directory for appName. False when neither is usable.
    bool ResolveAppDataDirectory(const SChar* appName, const SChar* configured, SChar* outPath, u32 capacity);
    // Stops background callbacks. Contexts still running are destroyed after this, and their
    // apps' Shutdown sees no further completions.
    void BeginProcessShutdown();
    void ShutdownProcess();
}
