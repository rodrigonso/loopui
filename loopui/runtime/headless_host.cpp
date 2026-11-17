#include "loopui/pch.h"
#include "loopui/runtime/hosts.h"
#include "loopui/runtime/host_loop.h"
#include "loopui/runtime/process.h"
#include "loopui/platform/filesystem/filesystem.h"

// A headless context on the calling thread, run on the system clock.
namespace Runtime
{
    namespace
    {
        // Without vsync, chained frame requests and chatty worker wakes would spin a core, so
        // frames are capped near display rate.
        constexpr u64 c_minFrameIntervalUs = 4000;

        struct HeadlessHost
        {
            SChar AppDataDirectoryPath[FileSystem::MaxPathLength] = {};
            SEvent Wake = {};
        };

        u64 Clock(void*) { return HostLoop::Now(); }

        void Wake(void* user) { SEventSignal((SEvent*)user); }
    }

    int RunHeadless(const Config& config)
    {
        SArena arena = SArena_Make();
        HeadlessHost* host = SArena_PushAndZeroStruct(&arena, HeadlessHost);
        const bool resolved =
            ResolveAppDataDirectory(config.AppName, config.AppDataDirectory, host->AppDataDirectoryPath, FileSystem::MaxPathLength);
        S_FAIL_IF(config.AppDataDirectory && !resolved, S("Could not use the configured app data directory"));
        const SChar* appDataDirectory = resolved ? host->AppDataDirectoryPath : nullptr;
        SEvent* wake = &host->Wake;

        InitializeProcess({ config.AppName, config.LogName, appDataDirectory, false });
        EventQueue::Queue* events = EventQueue::Create(&arena, { wake, Clock, Wake });

        ContextDesc desc = {};
        desc.App = &config;
        desc.AppDataDirectory = appDataDirectory;
        desc.Events = events;
        desc.Headless = true;
        Context* context = CreateContext(desc);

        FrameOutput last = {};
        last.Reasons = FrameReason::Window;
        u64 lastTimeUs = 0;
        bool hasFrame = false;
        for (;;)
        {
            const bool waited = HostLoop::WaitForFrame(wake, last);
            // A wake consumed here is not lost: the frame drains everything posted before it.
            for (u64 sinceUs = HostLoop::Now() - lastTimeUs; hasFrame && sinceUs < c_minFrameIntervalUs;
                sinceUs = HostLoop::Now() - lastTimeUs)
            {
                SEventWaitFor(wake, (u32)((c_minFrameIntervalUs - sinceUs + 999) / 1000));
            }

            const u64 now = HostLoop::Now();
            FrameInput input = {};
            input.TimeUs = now;
            input.DeltaUs = hasFrame && !waited ? now - lastTimeUs : 0;
            last = Frame(context, input);
            lastTimeUs = now;
            hasFrame = true;
            if (last.ShutdownRequested) break;
        }

        // Background callbacks stop before the app shuts down; process exit abandons the work.
        BeginProcessShutdown();
        DestroyContext(context);
        ShutdownProcess();
        SArena_Release(&arena);
        return 0;
    }
}
