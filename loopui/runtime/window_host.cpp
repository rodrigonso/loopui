#include "loopui/pch.h"
#include "loopui/runtime/hosts.h"
#include "loopui/runtime/host_loop.h"
#include "loopui/runtime/process.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/windowing/windowing.h"

// A context in a native window. The window's thread pumps messages and posts input into the
// context's queue; a render thread of its own runs frames on the system clock and presents
// them, so a modal resize or move loop on the window thread never stalls drawing.
namespace Runtime
{
    namespace
    {
        struct WindowHost
        {
            const Config* App = nullptr;
            SChar AppDataDirectoryPath[FileSystem::MaxPathLength] = {};
            // Null when no directory could be resolved: the app runs without persistence.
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

        Environment ReadEnvironment(const WindowHost* host)
        {
            Environment environment = {};
            environment.Viewport = Windowing::GetClientSize();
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
            bool appearanceApplied = false;
            bool dark = true;
            for (;;)
            {
                const bool waited = HostLoop::WaitForFrame(&host->Wake, last);
                const u64 now = HostLoop::Now();

                FrameInput input = {};
                input.TimeUs = now;
                input.DeltaUs = hasFrame && !waited ? now - lastTimeUs : 0;
                input.Environment = ReadEnvironment(host);
                input.Target = target;
                last = Frame(context, input);
                lastTimeUs = now;
                hasFrame = true;
                if (last.ShutdownRequested) break;

                Windowing::SetCursor(last.Cursor);
                Windowing::SetAppBarDragAreas(last.DragAreas, last.DragAreaCount);
                if (!appearanceApplied || last.Dark != dark)
                {
                    appearanceApplied = true;
                    dark = last.Dark;
                    Windowing::RefreshAppearance(dark);
                    last.Reasons |= FrameReason::Window;
                }
                if (!shown)
                {
                    shown = true;
                    Windowing::ShowAndFocus(host->Window);
                    last.Reasons |= FrameReason::Window;
                }
            }

            // Background callbacks stop before the app shuts down; process exit abandons the work.
            BeginProcessShutdown();
            DestroyContext(context);
            Renderer::DestroyTarget(target);
            Windowing::Destroy(host->Window);
        }
    }

    int RunWindow(const Config& config)
    {
        SArena arena = SArena_Make();
        WindowHost* host = SArena_PushAndZeroStruct(&arena, WindowHost);
        host->App = &config;
        const bool resolved =
            ResolveAppDataDirectory(config.AppName, config.AppDataDirectory, host->AppDataDirectoryPath, FileSystem::MaxPathLength);
        S_FAIL_IF(config.AppDataDirectory && !resolved, S("Could not use the configured app data directory"));
        host->AppDataDirectory = resolved ? host->AppDataDirectoryPath : nullptr;

        InitializeProcess({ config.AppName, config.LogName, host->AppDataDirectory, true });
        host->Events = EventQueue::Create(&arena, { host, Clock, Wake });
        Windowing::Initialize(&arena);
        const int result = Windowing::Run({ config.AppName, host->Events }, RenderThreadMain, host);
        ShutdownProcess();
        SArena_Release(&arena);
        return result;
    }
}
