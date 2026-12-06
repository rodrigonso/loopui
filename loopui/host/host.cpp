#include "loopui/pch.h"
#include "loopui/core/time.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/host/context_internal.h"
#include "loopui/host/host.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/platform/logging/logger_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"

namespace Host
{
    namespace
    {
        constexpr u64 c_minHeadlessFrameIntervalUs = 4000;
        constexpr u64 c_wakeFrameDeltaUs = 16667;

        u64 NowUs() { return Time::GetTickCountUs(); }

        u64 Clock(void*) { return NowUs(); }

        void WakeEvent(void* user) { SEventSignal((SEvent*)user); }

        bool WaitForFrame(SEvent* wake, const FrameOutput& last)
        {
            if (last.Reasons) return false;
            if (!last.WakeAtUs)
            {
                SEventWait(wake);
                return true;
            }

            const u64 now = NowUs();
            if (last.WakeAtUs <= now) return false;
            const u64 remainingUs = last.WakeAtUs - now;
            const u64 timeoutMs = remainingUs / 1000 + (remainingUs % 1000 != 0 ? 1 : 0);
            SEventWaitFor(wake, timeoutMs > UINT32_MAX ? UINT32_MAX : (u32)timeoutMs);
            return true;
        }

        const SChar* ResolveConfiguredAppDataDirectory(const Config& config, SChar* buffer, u32 capacity)
        {
            const bool resolved = ResolveAppDataDirectory(config.AppName, config.AppDataDirectory, buffer, capacity);
            S_FAIL_IF(config.AppDataDirectory && !resolved, S("Could not use the configured app data directory"));
            return resolved ? buffer : nullptr;
        }

        struct WindowHost
        {
            const Config* App = nullptr;
            SChar AppDataDirectoryPath[FileSystem::MaxPathLength] = {};
            const SChar* AppDataDirectory = nullptr;
            EventQueue::Queue* Events = nullptr;
            SEvent Wake = {};
            Windowing::Handle Window = {};
        };

        bool SetClipboardText(void*, const SChar* text, u32 length) { return Input::Internal::Clipboard::SetText(text, length); }

        SChar* GetClipboardText(void*, SArena* arena, u32* outLength) { return Input::Internal::Clipboard::GetText(arena, outLength); }

        void RunWindowCommand(void* user, UI::WindowCommand command)
        {
            const Windowing::Handle window = ((WindowHost*)user)->Window;
            switch (command)
            {
            case UI::WindowCommand::Minimize:
                Windowing::Minimize(window);
                break;
            case UI::WindowCommand::ToggleMaximize:
                Windowing::ToggleMaximize(window, Windowing::IsMaximized(window));
                break;
            case UI::WindowCommand::Close:
                Windowing::Close(window);
                break;
            }
        }

        UI::Environment ReadEnvironment(const WindowHost* host, u32* outMetricsGeneration = nullptr)
        {
            UI::Environment environment = {};
            environment.Viewport = Windowing::GetClientSize(outMetricsGeneration);
            environment.Scale = Windowing::GetScaleFactor();
            environment.AppBar = Windowing::GetAppBarMetrics();
            environment.DoubleClickTimeMs = Input::GetDoubleClickTimeMs();
            environment.SystemDark = Windowing::IsSystemThemeDark();
            environment.ReducedMotion = Windowing::IsReducedMotion();
            environment.Maximized = Windowing::IsMaximized(host->Window);
            return environment;
        }

        void RenderThreadMain(void* user)
        {
            WindowHost* host = (WindowHost*)user;
            Crash::PrepareThread();
            host->Window = Windowing::GetMainWindow();
            Renderer::Target* target = Renderer::CreateWindowTarget(host->Window);

            ContextDesc desc = {};
            desc.App = host->App;
            desc.AppDataDirectory = host->AppDataDirectory;
            desc.Events = host->Events;
            desc.Services = { host, SetClipboardText, GetClipboardText, RunWindowCommand };
            desc.Environment = ReadEnvironment(host);
            Context* context = CreateContext(desc);

            FrameOutput last = {};
            last.Reasons = UI::FrameReason::Window;
            u64 lastTimeUs = 0;
            bool hasFrame = false;
            bool shown = false;
            bool dark = true;
            for (;;)
            {
                const bool waited = WaitForFrame(&host->Wake, last);
                Renderer::WaitForTarget(target);
                const u64 now = NowUs();

                u32 metricsGeneration = 0;
                FrameInput input = {};
                input.TimeUs = now;
                const u64 elapsedUs = hasFrame && now > lastTimeUs ? now - lastTimeUs : 0;
                input.DeltaUs = waited && elapsedUs > c_wakeFrameDeltaUs ? c_wakeFrameDeltaUs : elapsedUs;
                input.Environment = ReadEnvironment(host, &metricsGeneration);
                input.Target = target;
                last = RunFrame(context, input);
                lastTimeUs = now;
                hasFrame = true;
                if (last.ShutdownRequested) break;
                Windowing::NotifyFramePresented(metricsGeneration);

                Windowing::SetCursor(last.Cursor);
                Windowing::SetDropAccepted(last.DropAcceptedKinds, last.DropEventsRead);
                Windowing::SetAppBarDragAreas(last.DragAreas, last.DragAreaCount);
                if (last.Dark != dark)
                {
                    dark = last.Dark;
                    Windowing::RefreshAppearance(dark);
                    last.Reasons |= UI::FrameReason::Window;
                }
                if (!shown)
                {
                    shown = true;
                    Windowing::ShowAndFocus(host->Window);
                    Log::Internal::FlushDeferred();
                }
            }

            BeginProcessShutdown();
            DestroyContext(context);
            Renderer::DestroyTarget(target);
            Windowing::Destroy(host->Window);
        }

        struct HeadlessHost
        {
            SChar AppDataDirectoryPath[FileSystem::MaxPathLength] = {};
            SEvent Wake = {};
        };
    }

    int RunWindow(const Config& config)
    {
        SArena* arena = SArena_Create({ .Name = "window host" });
        WindowHost* host = SArena_Push<WindowHost>(arena);
        host->App = &config;
        host->AppDataDirectory = ResolveConfiguredAppDataDirectory(config, host->AppDataDirectoryPath, FileSystem::MaxPathLength);

        InitializeProcess({ config.AppName, config.LogName, host->AppDataDirectory, true });
        host->Events = EventQueue::Create(arena, { &host->Wake, Clock, WakeEvent });
        Windowing::Initialize(arena);
        const Windowing::LaunchConfig launch = {
            .AppName = config.AppName,
            .Events = host->Events,
            .OnShutdownRequested = [](void*) { RequestShutdown(); },
            .OnRedrawRequested = [](void*) { UI::RequestNextFrame(UI::FrameReason::Window); },
            .OnTextRenderingChanged = [](void*) { Renderer::InvalidateTextRenderingParameters(); },
        };
        const int result = Windowing::Run(launch, RenderThreadMain, host);
        ShutdownProcess();
        EventQueue::Destroy(host->Events);
        SArena_Release(arena);
        return result;
    }

    int RunHeadless(const Config& config)
    {
        SArena* arena = SArena_Create({ .Name = "headless host" });
        HeadlessHost* host = SArena_Push<HeadlessHost>(arena);
        const SChar* appDataDirectory = ResolveConfiguredAppDataDirectory(config, host->AppDataDirectoryPath, FileSystem::MaxPathLength);
        SEvent* wake = &host->Wake;

        InitializeProcess({ config.AppName, config.LogName, appDataDirectory, false });
        EventQueue::Queue* events = EventQueue::Create(arena, { wake, Clock, WakeEvent });

        ContextDesc desc = {};
        desc.App = &config;
        desc.AppDataDirectory = appDataDirectory;
        desc.Events = events;
        desc.Headless = true;
        Context* context = CreateContext(desc);

        FrameOutput last = {};
        last.Reasons = UI::FrameReason::Window;
        u64 lastTimeUs = 0;
        bool hasFrame = false;
        for (;;)
        {
            const bool waited = WaitForFrame(wake, last);
            for (u64 sinceUs = NowUs() - lastTimeUs; hasFrame && sinceUs < c_minHeadlessFrameIntervalUs; sinceUs = NowUs() - lastTimeUs)
            {
                SEventWaitFor(wake, (u32)((c_minHeadlessFrameIntervalUs - sinceUs + 999) / 1000));
            }

            const u64 now = NowUs();
            FrameInput input = {};
            input.TimeUs = now;
            input.DeltaUs = hasFrame && !waited ? now - lastTimeUs : 0;
            last = RunFrame(context, input);
            lastTimeUs = now;
            hasFrame = true;
            if (last.ShutdownRequested) break;
        }

        BeginProcessShutdown();
        DestroyContext(context);
        ShutdownProcess();
        EventQueue::Destroy(events);
        SArena_Release(arena);
        return 0;
    }
}
