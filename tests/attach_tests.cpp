#include "tests/test_common.h"
#include "tests/controls/src/automation.h"
#include "loopui/entry_internal.h"
#include "loopui/core/json.h"
#include "loopui/host/host.h"
#include "loopui/host/host_internal.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/platform/filesystem/filesystem_internal.h"
#include "loopui/renderer/internal/draw_list.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/materials.h"
#include <initializer_list>
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#include <dwmapi.h>
#include <dwrite.h>
#endif

namespace
{
    namespace Platform = Harness::Platform;
    using LoopTest::Expect;
    constexpr u32 c_path = FileSystem::MaxPathLength;
    SChar g_cli[c_path];
    const SChar* g_directory = nullptr;
    UI::TextInput::State* g_field = nullptr;
    bool g_driven = false;
    bool g_sharedBetweenCommands = false;
    Controls::DriverFeedback g_feedback;
    u32 g_authorizations = 0;
    u64 g_clickedAt = 0;

    Host::Config WindowConfig()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIAttachTests");
        config.AppDataDirectory = g_directory;
        config.Automation = Host::AutomationMode::Attach;
        config.Driven = [](bool driven) { g_driven = driven; };
        config.OnAutomationAction = [](const Host::AutomationAction& action) { g_feedback.OnAction(action); };
        config.Initialize = [](SArena*, SArena*, const SChar* directory)
        {
            Host::SetAutomationPermissionMode(Host::AutomationPermissionMode::AppPrompt);
            Host::SetAutomationActionDelay(300);
            if (!g_directory) g_directory = directory;
            g_field = UI::TextInput::MakeState(100);
        };
        config.Build = []
        {
            SArena* frame = UI::GetArena();
            const auto driver = Host::GetAutomationState();
            const auto request = driver.PendingRequest;
            if (request.Id)
            {
                static u64 seen = 0;
                if (seen != request.Id)
                {
                    seen = request.Id;
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                }
                else
                {
                    const bool identified = request.ProcessId && request.Executable && request.Executable[0];
                    Host::RespondToAutomationRequest(request.Id, identified && ++g_authorizations > 1);
                }
            }
            if (driver.Authorized && !driver.Connected) g_sharedBetweenCommands = true;
            UI::AppBar::Begin(S("app_bar"));
            Controls::BuildSharingStatus(driver, g_feedback);
            UI::AppBar::PlatformControls();
            UI::AppBar::End();
            UI::BeginContainer(S("panel"), UI::ElementOptions{}.Column().Gap(8).Padding(UI::Padding(UI::Sp(60))));
            UI::TextInput::Build(S("field"), g_field, UI::TextInput::Options{}.Width(UI::SizePixels(220)));
            if (UI::Button::Build(S("action"), SString_Literal(frame, S("Click"))).Activated())
            {
                g_clickedAt = UI::GetFrameTimeUs();
                UI::RequestFrameAfter(100000);
            }
            if (g_clickedAt && UI::GetFrameTimeUs() >= g_clickedAt + 100000) UI::Text(S("done"), SString_Literal(frame, S("Done")));
            if (UI::Button::Build(S("interrupt"), SString_Literal(frame, S("Interrupt"))).MousePressed(Input::PointerButton::Left))
                EventQueue::Sink(EventQueue::Current()).Scroll({ .Y = 1 }, 0);
            if (g_authorizations == 2) UI::Text(S("approved_once"), SString_Literal(frame, S("Approved once")));
            if (g_driven && driver.Connected && !UI::IsAutomated()) UI::Text(S("driven"), SString_Literal(frame, S("Attached")));
            if (g_sharedBetweenCommands) UI::Text(S("shared"), SString_Literal(frame, S("Sharing")));
            UI::EndContainer();
            Controls::BuildDriverPointer(driver, g_feedback);
            if (FileSystem::Exists(FileSystem::JoinPath(frame, g_directory, S("finish")))) Host::RequestShutdown();
            UI::RequestFrameAfter(500000);
        };
        config.Shutdown = [] { UI::TextInput::ReleaseState(g_field); };
        return config;
    }

    void Ipc_AbandonedEndpoint_AllowsNewListener(const SChar* self)
    {
        LoopTest::TempDir dir(S("listener"));
        SChar output[c_path], endpoint[Ipc::MaxEndpointLength];
        if (!Expect(dir.Ready && dir.Join(S("output.txt"), output, c_path), "listener test paths")) return;
        SStr_Format(endpoint, S("loopui-test-%llu"), (unsigned long long)SCurrentProcessId());
        const SChar* args[] = { self, S("--abandon-listener"), endpoint };
        int code = -1;
        if (!LoopTest::RunChild(args, output, &code) || !Expect(code == 0, "leave endpoint without cleanup")) return;
        if (!Expect(Ipc::Listen(endpoint) == Ipc::Result::Success, "reclaim abandoned endpoint")) return;
        Expect(LoopTest::RunChild(args, output, &code) && code == 1, "cannot replace a live listener");
        Ipc::StopListening();
    }

    const char* ReadOutput(SArena* arena, const SChar* path)
    {
        byte* data = nullptr;
        u64 size = 0;
        return FileSystem::ReadEntireFile(path, arena, &data, &size, 1 << 20) ? (const char*)data : nullptr;
    }

    bool RunCli(const SChar* output, int expected, auto... words)
    {
        const SChar* args[] = { g_cli, words... };
        int code = -1;
        return LoopTest::RunChild(args, output, &code) && Expect(code == expected, "CLI exit code");
    }

    bool MonitorSupportsClearType()
    {
#if S_PLATFORM_WINDOWS
        const auto monitor = MonitorFromWindow((HWND)Host::GetNativeWindowHandle(), MONITOR_DEFAULTTONEAREST);
        IDWriteFactory* factory = nullptr;
        S_FAIL_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&factory)));
        IDWriteRenderingParams* params = nullptr;
        S_FAIL_IF_FAILED(factory->CreateMonitorRenderingParams(monitor, &params));
        const bool enabled = params->GetPixelGeometry() != DWRITE_PIXEL_GEOMETRY_FLAT && params->GetClearTypeLevel() > 0;
        params->Release();
        factory->Release();
        return enabled;
#else
        return false;
#endif
    }

    void CheckBackdropText(bool clearType, UI::WindowMaterial backdrop)
    {
        using Renderer::ShadingType;
        const ShadingType normal = clearType ? ShadingType::GlyphClearType : ShadingType::GlyphGrayscale;
        const ShadingType bare = backdrop == UI::WindowMaterial::Solid ? normal : ShadingType::GlyphGrayscale;
        const auto& instances = Renderer::Internal::CurrentDrawList().Instances;
        u32 glyphs = 0;
        for (u32 i = 0; i < instances.Count; ++i)
        {
            const auto kind = (ShadingType)(instances.Data[i].Flags & LoopUIShadingTypeMask);
            if (kind != ShadingType::GlyphClearType && kind != ShadingType::GlyphGrayscale) continue;
            Expect(kind == (glyphs == 0 ? normal : bare), "only text over the native material falls back to grayscale");
            ++glyphs;
        }
        Expect(glyphs == 2, "the card and backdrop each rendered one glyph");
    }

    int Window_BackdropChanges_ClearOnlyWhenNativeMaterialIsActive()
    {
        using UI::WindowMaterial;
        static constexpr WindowMaterial modes[] = {
            WindowMaterial::Solid, WindowMaterial::Subtle, WindowMaterial::Solid, WindowMaterial::Layered, WindowMaterial::Solid,
            WindowMaterial::Frost, WindowMaterial::Subtle, WindowMaterial::Layered, WindowMaterial::Solid
        };
        struct Run
        {
            Host::Instance* Host = nullptr;
            u32 Index = 0;
            bool Native = Windowing::Internal::BackdropsAllowed();
            bool ClearType = false;
            bool SawHandoff = false;
        } run;

        LoopTest::TempDir dir(S("backdrops"));
        if (!Expect(dir.Ready, "backdrop test directory")) return 1;
        Host::Config config = {};
        config.AppName = S("WindowMaterials");
        config.AppDataDirectory = dir.Path;
        config.Initialize = [](SArena*, SArena*, const SChar*)
        {
            const UI::WindowMaterialStyle style = {
                .TintColor = Color(255, 0, 80, 12), .TintOpacity = 0.4f, .FallbackColor = Color(0x274869)
            };
            Expect(UI::Materials::SetWindowPreset(WindowMaterial::Frost, style), "set the Frost preset");
        };
        config.Build = []
        {
            auto& test = *Host::GetAppData<Run>();
            const auto applied = Host::GetFrameBackdrop(test.Host);
            if (applied.Requested == modes[test.Index] && applied.Transition != Windowing::BackdropTransition::None
                && UI::GetEnvironment().WindowMaterial == WindowMaterial::Solid)
            {
                test.SawHandoff = true;
                Expect(applied.Native != WindowMaterial::Solid, "the native material stays behind the opaque handoff frame");
            }
            UI::AppBar::Options bar;
            if (UI::Settings::GetWindowMaterial() == WindowMaterial::Layered) bar.BackgroundColor(Color(0x123456));
            UI::AppBar::Begin(S("bar"), bar);
            UI::AppBar::End();
            const auto label = SString_Literal(UI::GetArena(), S("A"));
            UI::BeginContainer(S("content"), UI::ElementOptions{}.Column().Padding(48));
            UI::BeginContainer(S("card"), UI::ElementOptions{}.BackgroundColor(Color(0x333333)).Padding(12));
            UI::Text(S("covered"), label);
            UI::EndContainer();
            UI::Text(S("bare"), label);
            UI::EndContainer();
        };
        config.End = []
        {
            auto& test = *Host::GetAppData<Run>();
            const WindowMaterial requested = modes[test.Index];
            const auto applied = Host::GetFrameBackdrop(test.Host);
            const auto& frame = UI::GetEnvironment();
            if (applied.Requested != requested || applied.Transition != Windowing::BackdropTransition::None || frame.WindowMaterial != applied.Native) return;
#if S_PLATFORM_WINDOWS
            DWM_SYSTEMBACKDROP_TYPE material = {};
            const HWND hwnd = (HWND)Host::GetNativeWindowHandle();
            const HRESULT hr = DwmGetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &material, sizeof(material));
            if (test.Index == 0 && hr == E_INVALIDARG) test.Native = false;
            if (test.Native && test.Index != 0)
            {
                constexpr DWM_SYSTEMBACKDROP_TYPE expected[] = { DWMSBT_NONE, DWMSBT_MAINWINDOW, DWMSBT_TABBEDWINDOW, DWMSBT_TRANSIENTWINDOW };
                Expect(SUCCEEDED(hr) && material == expected[(u8)requested], "DWM applied the requested material");
            }
#endif
            if (test.Native && test.Index)
            {
                const bool needsHandoff = requested == WindowMaterial::Solid || modes[test.Index - 1] == WindowMaterial::Solid;
                Expect(test.SawHandoff == needsHandoff, "only switches to or from Solid need an opaque frame");
            }
            test.SawHandoff = false;
            const WindowMaterial expectedMode = test.Native ? requested : WindowMaterial::Solid;
            Expect(UI::Settings::GetWindowMaterial() == requested, "preference survives native fallback");
            Expect(frame.WindowMaterial == expectedMode, "frame uses the material allowed by the system");
            if (test.Index == 0)
            {
                test.ClearType = MonitorSupportsClearType();
                printf("Window materials: %s, %s\n", test.Native ? "native materials" : "solid fallback", test.ClearType ? "ClearType" : "grayscale");
            }
            CheckBackdropText(test.ClearType, expectedMode);
            const auto scratch = SArena_BeginScratch();
            const auto pixels = Host::ReadFrame(test.Host, { 8, 8, 9, (i32)frame.Viewport.Height / 2 }, scratch.Arena);
            if (Expect(pixels.Data && pixels.Height, "read window and app bar"))
            {
                const auto pixel = [&](u32 y)
                {
                    const auto* bgra = pixels.Data + y * pixels.Stride;
                    return Color(bgra[2], bgra[1], bgra[0], bgra[3]);
                };
                const Color bar = pixel(0);
                const Color body = pixel(pixels.Height - 1);
                if (expectedMode == WindowMaterial::Frost)
                    Expect(body == Color(102, 0, 32, 102), "the native tint is premultiplied once");
                else if (requested == WindowMaterial::Frost)
                    Expect(body == Color(0x274869), "opaque fallback color");
#if S_PLATFORM_MACOS
                else if (expectedMode == WindowMaterial::Subtle || expectedMode == WindowMaterial::Layered)
                {
                    const bool dark = UI::Settings::IsEffectiveThemeDark();
                    const f32 opacity = expectedMode == WindowMaterial::Subtle ? (dark ? 0.50f : 0.60f) : (dark ? 0.25f : 0.30f);
                    Expect(body.A == Color().WithOpacity(opacity).A, "the window clear applies the preset's theme tint");
                }
#endif
                else Expect(body.A == (expectedMode == WindowMaterial::Solid ? 255 : 0), "window clear matches native material");

                if (requested == WindowMaterial::Layered) Expect(bar == Color(0x123456), "explicit app bar fill wins");
                else if (expectedMode != WindowMaterial::Solid) Expect(bar == body, "default app bar reveals the tinted material");
                else Expect(bar.A == 255, "solid app bar stays opaque");
            }
            SArena_EndScratch(scratch);
            if (++test.Index == LoopUI::ArrayCount(modes)) Host::RequestShutdown();
            else UI::Settings::SetWindowMaterial(modes[test.Index]);
        };
        Host::WindowHooks hooks = {};
        hooks.User = &run;
        hooks.Started = [](void* user, Host::Instance* instance)
        {
            static_cast<Run*>(user)->Host = instance;
            Host::SetAppData(user);
        };
        const int result = Host::RunWindow(config, hooks);
        Expect(run.Index == LoopUI::ArrayCount(modes), "all backdrop changes presented");
        return LoopTest::g_failures ? 1 : result;
    }

    enum class Failure { Listener, Registration };

    template <Failure failure> int RunFailureWindow()
    {
        LoopTest::TempDir dir(S("window-failure"));
        SChar log[c_path];
        if (!Expect(dir.Ready && dir.Join(S("attachfailure.log"), log, c_path), "failure log path")) return 1;
        static SChar registration[c_path];
        Host::Config config = {};
        config.AppName = S("AttachFailure");
        config.AppDataDirectory = dir.Path;
        config.Automation = Host::AutomationMode::Attach;
        config.Initialize = [](SArena*, SArena*, const SChar* directory)
        {
            // Redirect discovery for this child only, before the transport thread starts.
            static const SChar* root = directory;
            FileSystem::Internal::Bind({ .Resolve = [](void*, SArena* arena, FileSystem::Directory) -> const SChar*
            {
                return SArena_PushCopy(arena, root, SStr_Length(root) + 1);
            } });
            SChar windows[c_path], name[48];
            Automation::WindowRegistrationName(name, SCurrentProcessId());
            if (!Expect(Automation::WindowDirectory(windows, c_path) && FileSystem::JoinPath(windows, name, registration, c_path),
                    "private registration path")) return;
            if constexpr (failure == Failure::Listener) Ipc::StopListening();
            else Expect(FileSystem::MakeDirectory(registration), "block registration write");
        };
        config.Build = []
        {
            if constexpr (failure == Failure::Listener)
            {
                const bool listed = FileSystem::Exists(registration);
                if (UI::GetCurrentFrame() == 1) Expect(listed, "window registered before the first listener health check");
                if (listed && UI::GetCurrentFrame() < 120)
                {
                    UI::RequestFrameAfter(16000);
                    return;
                }
                Expect(!listed, "failed listener withdrawn while the window is still running");
            }
            else
            {
                SChar endpoint[Ipc::MaxEndpointLength];
                Automation::WindowEndpoint(endpoint, SCurrentProcessId());
                Ipc::Connection connection;
                Expect(Ipc::Connect(endpoint, &connection, 1000) == Ipc::Result::Success, "PID endpoint remains available");
                Ipc::Close(&connection);
            }
            Host::RequestShutdown();
        };
        const int result = Entry::RunInWindow(config);
        const auto scratch = SArena_BeginScratch();
        const char* text = ReadOutput(scratch.Arena, log);
        char fallback[64];
        snprintf(fallback, sizeof(fallback), "loopui attach %llu", (unsigned long long)SCurrentProcessId());
        Expect(text && strstr(text, failure == Failure::Listener ? "window listener failed" : fallback), "actionable log message");
        SArena_EndScratch(scratch);
        return LoopTest::g_failures ? 1 : result;
    }

    void Window_AutomationFailure_KeepsWindowRunning(const SChar* self)
    {
        LoopTest::TempDir dir(S("failure"));
        SChar output[c_path];
        if (!Expect(dir.Ready && dir.Join(S("output.txt"), output, c_path), "failure test paths")) return;
        for (const auto* mode : { S("--fail-listener"), S("--fail-registration") })
        {
            const SChar* args[] = { self, mode };
            int code = -1;
            if (LoopTest::RunChild(args, output, &code) && Expect(code == 0, "window handles automation failure")) continue;
            const auto scratch = SArena_BeginScratch();
            if (const char* text = ReadOutput(scratch.Arena, output)) fputs(text, stdout);
            SArena_EndScratch(scratch);
        }
    }

    void Session_BusyOffscreenApp_RetainsSessionForStop(const SChar* self)
    {
        LoopTest::TempDir dir(S("busy"));
        SChar output[c_path], session[32];
        if (!Expect(dir.Ready && dir.Join(S("cli.txt"), output, c_path), "offscreen test paths")) return;
        SStr_Format(session, S("busy-%llu"), (unsigned long long)SCurrentProcessId());
        if (!RunCli(output, 0, S("--session"), session, S("start"), self, S("--data-dir"), dir.Path)) return;
        const auto scratch = SArena_BeginScratch();
        byte* bytes = nullptr;
        u64 length = 0;
        Json::Value reply;
        Ipc::Connection busy;
        if (Expect(FileSystem::ReadEntireFile(output, scratch.Arena, &bytes, &length, 1 << 20)
                && Json::FromUtf8(scratch.Arena, (const char*)bytes, (u32)length, &reply)
                && Ipc::Connect(Json::AsString(Json::Get(Json::Get(&reply, S("result")), S("endpoint"))), &busy, 2000)
                    == Ipc::Result::Success, "keep the app's connection busy"))
        {
            RunCli(output, 2, S("--session"), session, S("stop"));
            Ipc::Close(&busy);
            RunCli(output, 0, S("--session"), session, S("assert"), S("field"));
        }
        RunCli(output, 0, S("--session"), session, S("stop"));
        SArena_EndScratch(scratch);
    }

    void Session_BetweenCommands_RunsUnlessStepped(const SChar* self)
    {
        LoopTest::TempDir dir(S("live"));
        SChar output[c_path], session[32];
        if (!Expect(dir.Ready && dir.Join(S("cli.txt"), output, c_path), "live test paths")) return;
        SStr_Format(session, S("live-%llu"), (unsigned long long)SCurrentProcessId());
        auto run = [&](auto... words) { return RunCli(output, 0, S("--session"), session, words...); };
        if (run(S("start"), self, S("--data-dir"), dir.Path))
        {
            run(S("click"), S("action"));
            SThreadSleep(500);
            run(S("assert"), S("done"));
        }
        if (run(S("start"), self, S("--data-dir"), dir.Path, S("--time"), S("stepped")))
        {
            run(S("click"), S("action"));
            SThreadSleep(500);
            run(S("assert"), S("done"), S("missing"));
            run(S("wait"), S("done"));
        }
        run(S("stop"));
    }

    void Cli_IncompatibleWindow_ReportsProtocolMismatch()
    {
        LoopTest::TempDir dir(S("protocol"));
        SChar output[c_path], endpoint[Ipc::MaxEndpointLength], pid[32];
        if (!Expect(dir.Ready && dir.Join(S("output.txt"), output, c_path), "protocol test paths")) return;
        SStr_Format(pid, S("%llu"), (unsigned long long)SCurrentProcessId());
        Automation::WindowEndpoint(endpoint, SCurrentProcessId());
        if (!Expect(Ipc::Listen(endpoint) == Ipc::Result::Success, "listen for attach")) return;
        const SChar* args[] = { g_cli, S("--session"), S("protocol-test"), S("attach"), pid };
        Platform::Process child;
        if (Expect(Platform::Launch(args, 5, output, &child), "launch attach"))
        {
            Ipc::Connection connection;
            if (Expect(Ipc::Accept(&connection, 5000) == Ipc::Result::Success, "accept attach"))
            {
                constexpr char hello[] = "{\"protocolVersion\":2}\n";
                Expect(Ipc::Write(connection, hello, sizeof(hello) - 1, 2000) == Ipc::Result::Success, "send old hello");
            }
            int code = 0;
            if (!Expect(Platform::WaitForExit(child, 5000, &code) == Platform::Result::Success, "attach exits")) Platform::Terminate(child);
            Platform::Release(&child);
            Ipc::Close(&connection);
            const auto scratch = SArena_BeginScratch();
            const char* text = ReadOutput(scratch.Arena, output);
            Expect(code == 2 && text && strstr(text, "protocol_mismatch") && strstr(text, "\"appVersion\":2")
                && strstr(text, "Upgrade the SDK"), "reject an old app before requesting control");
            SArena_EndScratch(scratch);
        }
        Ipc::StopListening();
    }

    void CheckUnauthorized(u64 pid)
    {
        SChar endpoint[Ipc::MaxEndpointLength];
        Automation::WindowEndpoint(endpoint, pid);
        Ipc::Connection connection;
        if (!Expect(Ipc::Connect(endpoint, &connection, 2000) == Ipc::Result::Success, "connect without CLI")) return;
        char buffer[1024];
        auto read = [&]()
        {
            u32 used = 0;
            while (used + 1 < sizeof(buffer))
            {
                u32 count = 0;
                if (Ipc::ReadSome(connection, buffer + used, (u32)sizeof(buffer) - used - 1, &count, 2000) != Ipc::Result::Success || !count) return false;
                used += count;
                buffer[used] = 0;
                if (buffer[used - 1] == '\n') return true;
            }
            return false;
        };
        Expect(read() && !strstr(buffer, "frame") && !strstr(buffer, "grant"), "public hello contains no UI or grant");
        constexpr char query[] = "{\"args\":[\"query\",\"field\"]}\n";
        Expect(Ipc::Write(connection, query, sizeof(query) - 1, 2000) == Ipc::Result::Success && read()
            && strstr(buffer, "authorization_required"), "direct query refused before authorization");
        constexpr char invalid[] = "{\"resume\":\"invalid\"}\n";
        Expect(Ipc::Write(connection, invalid, sizeof(invalid) - 1, 2000) == Ipc::Result::Success && read()
            && strstr(buffer, "authorization_expired"), "wrong grant refused");
        Ipc::Close(&connection);
    }

    void Cli_CommandHelp_ShowsOnlyRelevantUsage()
    {
        LoopTest::TempDir dir(S("help"));
        if (!Expect(dir.Ready, "help test directory")) return;
        const auto scratch = SArena_BeginScratch();
        auto help = [&](const SChar* file, int expected, auto... words) -> const char*
        {
            SChar output[c_path];
            if (!dir.Join(file, output, c_path) || !RunCli(output, expected, words...)) return nullptr;
            return ReadOutput(scratch.Arena, output);
        };
        const char* full = help(S("all"), 0, S("--session"), S("help-test"), S("--help"));
        const char* drag = help(S("drag"), 0, S("help"), S("drag"), S("--session"), S("help-test"));
        const char* flag = help(S("flag"), 0, S("--session"), S("help-test"), S("drag"), S("--help"));
        const char* query = help(S("query"), 0, S("query"), S("-h"));
        const char* unknown = help(S("unknown"), 2, S("help"), S("nonexistent"));
        Expect(full && strstr(full, "drag <target>") && strstr(full, "query [target]") && strstr(full, "http route")
            && strstr(full, "files changes"), "full command reference");
        Expect(drag && flag && !strcmp(drag, flag), "help drag and drag --help agree");
        Expect(drag && strstr(drag, "drag <target>") && strstr(drag, "--offset") && strstr(drag, "--observe")
            && !strstr(drag, "--interactive"), "drag help includes only relevant options");
        Expect(query && strstr(query, "--interactive") && strstr(query, "--in ID") && !strstr(query, "--offset"), "query help includes targeting");
        Expect(unknown && strstr(unknown, "invalid_arguments") && strstr(unknown, "nonexistent"), "unknown help topic identifies the command");
        SArena_EndScratch(scratch);
    }

#if S_PLATFORM_WINDOWS
    void Window_NativeButtonsAndEarlyQuit_DeliverCoordinatesAndRequestShutdown(SArena* arena)
    {
        Windowing::Initialize(arena);
        auto* queue = EventQueue::Create(arena);
        bool requested = false;
        const Windowing::LaunchConfig launch = {
            .AppName = S("LoopUIWindowInputTests"),
            .Events = EventQueue::Sink(queue),
            .OnShutdownRequested = [](void* user) { *static_cast<bool*>(user) = true; },
            .User = &requested,
        };
        const int result = Windowing::Run(launch, [](void*)
        {
            const HWND hwnd = (HWND)Windowing::GetMainWindow().Value;
            ::PostMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(32, 40));
            ::PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(-2, 45));
            ::PostThreadMessageW(::GetWindowThreadProcessId(hwnd, nullptr), WM_QUIT, 0, 0);
        }, nullptr);
        Expect(result == 0, "the hidden window exits when its render callback returns");
        EventQueue::Event event;
        auto next = [&](Input::EventKind kind) { return EventQueue::Pop(queue, &event) && event.Input.Kind == kind; };
        Expect(next(Input::EventKind::MouseMove) && event.Input.Position.X == 32 && event.Input.Position.Y == 40
                && next(Input::EventKind::PointerDown) && next(Input::EventKind::MouseMove)
                && event.Input.Position.X == -2 && event.Input.Position.Y == 45 && next(Input::EventKind::PointerUp),
            "native button messages establish their own positions, even outside the window");
        EventQueue::DrainCalls(queue);
        Expect(requested, "an early quit requests shutdown rather than abandoning the window");
        EventQueue::Destroy(queue);
    }
#endif

    void Window_Attach_DrivesAndLeavesRunning(const SChar* self)
    {
        LoopTest::TempDir dir(S("attach"));
        SChar output[c_path], image[c_path], finish[c_path], listing[c_path], session[64], pid[32];
        if (!Expect(dir.Ready && dir.Join(S("output.txt"), output, c_path) && dir.Join(S("capture.png"), image, c_path)
                && dir.Join(S("finish"), finish, c_path) && dir.Join(S("windows.json"), listing, c_path), "test paths")) return;
        Platform::Process child;
        const SChar* args[] = { self, S("--window"), dir.Path };
        if (!Expect(Platform::Launch(args, 3, output, &child), "launch window")) return;
        SStr_Format(pid, S("%llu"), (unsigned long long)child.Id);
        SStr_Format(session, S("attach-test-%s"), pid);
        auto run = [&](int expected, auto... words)
        {
            return RunCli(output, expected, S("--session"), session, words...);
        };
        run(2, S("attach"), pid);
        if (RunCli(listing, 0, S("windows")))
        {
            SArenaTemp scratch = SArena_BeginScratch();
            const char* text = ReadOutput(scratch.Arena, listing);
            Expect(text && strstr(text, "LoopUIAttachTests") && !strstr(text, "grant"), "window discovery");
            SArena_EndScratch(scratch);
        }
        if (run(0, S("attach"), S("LoopUIAttachTests")))
        {
            CheckUnauthorized(child.Id);
            run(0, S("assert"), S("driven"));
            run(2, S("attach"), pid);
            run(2, S("start"), S("--no-build"));
            run(0, S("status"));
            run(0, S("wait"), S("--user-idle"));
            run(0, S("query"), S("field"));
            run(0, S("assert"), S("shared"));
            run(0, S("assert"), S("driver_status"), S("label"), S("=="), S("Connected"));
            run(0, S("assert"), S("driver_pointer"), S("missing"));
            run(0, S("type"), S("field"), S("live"));
            run(0, S("key"), S("!"));
            run(0, S("assert"), S("driver_pointer"));
            run(1, S("click"), S("interrupt"));
            run(0, S("wait"), S("--user-idle"));
            run(0, S("assert"), S("driver_status"), S("label"), S("=="), S("Observing"));
            run(0, S("assert"), S("driver_pointer"), S("missing"));
            run(1, S("click"), S("action"));
            run(0, S("assert"), S("done"), S("missing"));
            run(0, S("query"), S("action"));
            run(0, S("click"), S("action"));
            run(0, S("wait"), S("done"));
            run(0, S("screenshot"), S("field"), S("--out"), image);
            Expect(FileSystem::GetSize(image) > 100, "nonempty window capture");
            run(0, S("clock"));
            run(0, S("prefer"));
            run(0, S("http"), S("requests"), S("--count"), S("0"));
            run(0, S("files"), S("changes"));
            run(1, S("http"), S("offline"));
            run(1, S("pointer"), S("down"), S("10,10"));
            run(1, S("desktop"), S("cancel"));
            run(1, S("files"), S("put"), S("test"), S("--from"), image);
            run(1, S("clock"), S("set"), S("2026-01-01"));
            run(1, S("step"), S("1"));
            run(1, S("prefer"), S("theme"), S("light"));
            run(1, S("resize"), S("640x480"));
            run(1, S("reload"));
            run(0, S("assert"), S("approved_once"));
            run(0, S("click"), S("stop_sharing"));
            run(2, S("query"), S("field"));
            run(0, S("detach"));
            run(0, S("attach"), pid);
            run(0, S("assert"), S("driver_pointer"), S("missing"));
            run(0, S("assert"), S("field"), S("value"), S("=="), S("live!"));
            run(0, S("stop"));
        }
        int exit = -1;
        Expect(Platform::WaitForExit(child, 0, &exit) == Platform::Result::Timeout, "stop leaves window open");
        FileSystem::WriteEntireFileAtomic(finish, "1", 1);
        if (!Expect(Platform::WaitForExit(child, 5000, &exit) == Platform::Result::Success, "window exits")) Platform::Terminate(child);
        Platform::Release(&child);
        Expect(exit == 0, "clean shutdown");
        const auto scratch = SArena_BeginScratch();
        const char* text = ReadOutput(scratch.Arena, output);
        Expect(text && strstr(text, "authorization_denied") && strstr(text, "authorization_expired")
            && !strstr(text, "grant"), "denial, revocation and private grants");
        if (LoopTest::g_failures && text) fputs(text, stdout);
        SArena_EndScratch(scratch);
    }
}

int main(int argc, char** argv)
{
    SArena* arena = SArena_Create();
    const auto args = Harness::Platform::ReadArguments(arena, argc, argv);
    int result = 0;
    if (args.Count > 1 && !SStr_Compare(args.Values[1], S("--harness")))
        result = Entry::Run(WindowConfig, args.Count, args.Values);
    else if (args.Count == 3 && !SStr_Compare(args.Values[1], S("--abandon-listener")))
    {
        const auto listening = Ipc::Listen(args.Values[2]);
        result = listening == Ipc::Result::Success ? 0 : listening == Ipc::Result::AlreadyExists ? 1 : 2;
    }
    else if (args.Count == 2 && !SStr_Compare(args.Values[1], S("--backdrops")))
        result = Window_BackdropChanges_ClearOnlyWhenNativeMaterialIsActive();
    else if (args.Count == 2 && !SStr_Compare(args.Values[1], S("--fail-listener"))) result = RunFailureWindow<Failure::Listener>();
    else if (args.Count == 2 && !SStr_Compare(args.Values[1], S("--fail-registration"))) result = RunFailureWindow<Failure::Registration>();
    else if (args.Count == 3 && !SStr_Compare(args.Values[1], S("--window")))
    {
        g_directory = args.Values[2];
        result = Entry::Run(WindowConfig, args.Count, args.Values);
    }
    else
    {
        Ipc_AbandonedEndpoint_AllowsNewListener(args.Values[0]);
        Window_AutomationFailure_KeepsWindowRunning(args.Values[0]);
        if (Expect(Platform::GetEnv(S("LOOPUI_TEST_CLI"), g_cli, c_path), "LOOPUI_TEST_CLI is set"))
        {
            Session_BusyOffscreenApp_RetainsSessionForStop(args.Values[0]);
            Session_BetweenCommands_RunsUnlessStepped(args.Values[0]);
            Cli_IncompatibleWindow_ReportsProtocolMismatch();
            Cli_CommandHelp_ShowsOnlyRelevantUsage();
            Window_Attach_DrivesAndLeavesRunning(args.Values[0]);
        }
#if S_PLATFORM_WINDOWS
        Window_NativeButtonsAndEarlyQuit_DeliverCoordinatesAndRequestShutdown(arena);
#endif
        result = LoopTest::g_failures ? 1 : 0;
    }
    SArena_Release(arena);
    return result;
}
