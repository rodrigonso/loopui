#include "loopui/pch.h"
#include "loopui/host/hosts.h"
#include "loopui/host/host_loop.h"
#include "loopui/host/process.h"
#include "loopui/platform/crash/crash.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/windowing/windowing.h"

namespace Host
{
    namespace
    {
        struct WindowHost
        {
            const Config* App = nullptr;
            SChar AppDataDirectoryPath[FileSystem::MaxPathLength] = {};
            const SChar* AppDataDirectory = nullptr;
            EventQueue::Queue* Events = nullptr;
            SEvent Wake = {};
            Windowing::Handle Window = {};
        };

        u64 Clock(void*) { return HostLoop::Now(); }

        void Wake(void* user) { SEventSignal(&((WindowHost*)user)->Wake); }

        bool SetClipboardText(void*, const SChar* text, u32 length) { return Input::Internal::Clipboard::SetText(text, length); }

        SChar* GetClipboardText(void*, SArena* arena, u32* outLength) { return Input::Internal::Clipboard::GetText(arena, outLength); }

        void RunWindowCommand(void* user, WindowCommand command)
        {
            const Windowing::Handle window = ((WindowHost*)user)->Window;
            switch (command)
            {
            case WindowCommand::Minimize:
                Windowing::Minimize(window);
                break;
            case WindowCommand::ToggleMaximize:
                Windowing::ToggleMaximize(window, Windowing::IsMaximized(window));
                break;
            case WindowCommand::Close:
                Windowing::Close(window);
                break;
            }
        }

        Environment ReadEnvironment(const WindowHost* host, u32* outMetricsGeneration = nullptr)
        {
            Environment environment = {};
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
            last.Reasons = FrameReason::Window;
            u64 lastTimeUs = 0;
            bool hasFrame = false;
            bool shown = false;
            bool dark = true;
            for (;;)
            {
                const bool waited = HostLoop::WaitForFrame(&host->Wake, last);
                Renderer::WaitForTarget(target);
                const u64 now = HostLoop::Now();

                u32 metricsGeneration = 0;
                FrameInput input = {};
                input.TimeUs = now;
                constexpr u64 c_wakeFrameDeltaUs = 16667;
                const u64 elapsedUs = hasFrame && now > lastTimeUs ? now - lastTimeUs : 0;
                input.DeltaUs = waited && elapsedUs > c_wakeFrameDeltaUs ? c_wakeFrameDeltaUs : elapsedUs;
                input.Environment = ReadEnvironment(host, &metricsGeneration);
                input.Target = target;
                last = Frame(context, input);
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
                    last.Reasons |= FrameReason::Window;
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
    }

    int RunWindow(const Config& config)
    {
        SArena* arena = SArena_Create({ .Name = "window host" });
        WindowHost* host = SArena_Push<WindowHost>(arena);
        host->App = &config;
        const bool resolved =
            ResolveAppDataDirectory(config.AppName, config.AppDataDirectory, host->AppDataDirectoryPath, FileSystem::MaxPathLength);
        S_FAIL_IF(config.AppDataDirectory && !resolved, S("Could not use the configured app data directory"));
        host->AppDataDirectory = resolved ? host->AppDataDirectoryPath : nullptr;

        InitializeProcess({ config.AppName, config.LogName, host->AppDataDirectory, true });
        host->Events = EventQueue::Create(arena, { host, Clock, Wake });
        Windowing::Initialize(arena);
        const Windowing::LaunchConfig launch = {
            .AppName = config.AppName,
            .Events = host->Events,
            .OnShutdownRequested = [](void*) { RequestShutdown(); },
            .OnRedrawRequested = [](void*) { RequestNextFrame(FrameReason::Window); },
            .OnTextRenderingChanged = [](void*) { Renderer::InvalidateTextRenderingParameters(); },
        };
        const int result = Windowing::Run(launch, RenderThreadMain, host);
        ShutdownProcess();
        EventQueue::Destroy(host->Events);
        SArena_Release(arena);
        return result;
    }
}
