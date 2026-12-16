#include "tests/test_common.h"
#include "tests/controls/src/automation.h"
#include "loopui/entry_internal.h"
#include "loopui/core/json.h"
#include "loopui/host/host.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace
{
    namespace Platform = Harness::Platform;
    using LoopTest::Expect;
    constexpr u32 c_path = FileSystem::MaxPathLength;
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
        config.Authorize = [](const Host::AutomationClient& client)
        {
            return client.ProcessId && client.Executable && client.Executable[0] && ++g_authorizations > 1;
        };
        config.Driven = [](bool driven) { g_driven = driven; };
        config.OnAutomationAction = [](const Host::AutomationAction& action) { g_feedback.OnAction(action); };
        config.Initialize = [](SArena*, SArena*, const SChar* directory)
        {
            Host::SetAutomationActionDelay(300);
            if (!g_directory) g_directory = directory;
            g_field = UI::TextInput::MakeState(100);
        };
        config.Build = []
        {
            SArena* frame = UI::GetArena();
            const auto driver = Host::GetAutomationState();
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
                EventQueue::PostScroll(EventQueue::Current(), { .Y = 1 }, 0);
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

    void Session_BusyOffscreenApp_RetainsSessionForStop(const SChar* self)
    {
        LoopTest::TempDir dir(S("busy"));
        SChar cli[c_path], output[c_path], session[32];
        if (!Expect(dir.Ready && dir.Join(S("cli.txt"), output, c_path)
                && Platform::GetEnv(S("LOOPUI_TEST_CLI"), cli, c_path), "offscreen test paths")) return;
        SStr_Format(session, S("busy-%llu"), (unsigned long long)SCurrentProcessId());
        const SChar* start[] = { cli, S("--session"), session, S("start"), self, S("--data-dir"), dir.Path };
        const SChar* stop[] = { cli, S("--session"), session, S("stop") };
        int code = -1;
        if (!LoopTest::RunChild(start, output, &code) || !Expect(code == 0, "start offscreen app")) return;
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
            Expect(LoopTest::RunChild(stop, output, &code) && code == 2, "stop must not claim the busy app exited");
            Ipc::Close(&busy);
            const SChar* check[] = { cli, S("--session"), session, S("assert"), S("field") };
            Expect(LoopTest::RunChild(check, output, &code) && code == 0, "busy session still available");
        }
        Expect(LoopTest::RunChild(stop, output, &code) && code == 0, "retry stop");
        SArena_EndScratch(scratch);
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

    void Window_Attach_DrivesAndLeavesRunning(const SChar* self)
    {
        LoopTest::TempDir dir(S("attach"));
        SChar cli[c_path], output[c_path], image[c_path], finish[c_path], session[64], pid[32];
        if (!Expect(dir.Ready && dir.Join(S("output.txt"), output, c_path) && dir.Join(S("capture.png"), image, c_path)
                && dir.Join(S("finish"), finish, c_path) && Platform::GetEnv(S("LOOPUI_TEST_CLI"), cli, c_path), "test paths")) return;
        Platform::Process child;
        const SChar* args[] = { self, S("--window"), dir.Path };
        if (!Expect(Platform::Launch(args, 3, output, &child), "launch window")) return;
        SStr_Format(pid, S("%llu"), (unsigned long long)child.Id);
        SStr_Format(session, S("attach-test-%s"), pid);
        auto run = [&](int expected, auto... words)
        {
            const SChar* cmd[] = { cli, S("--session"), session, words... };
            int code = -1;
            return LoopTest::RunChild(cmd, output, &code) && Expect(code == expected, "CLI exit code");
        };
        run(2, S("attach"), pid);
        SChar listing[c_path];
        dir.Join(S("windows.json"), listing, c_path);
        const SChar* list[] = { cli, S("windows") };
        int listExit = -1;
        if (LoopTest::RunChild(list, listing, &listExit))
        {
            SArenaTemp scratch = SArena_BeginScratch();
            byte* data = nullptr;
            u64 length = 0;
            Expect(listExit == 0 && FileSystem::ReadEntireFile(listing, scratch.Arena, &data, &length, 1 << 20)
                && strstr((const char*)data, "LoopUIAttachTests") && !strstr((const char*)data, "grant"), "window discovery");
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
            run(0, S("assert"), S("driver_status.label"), S("=="), S("Connected"));
            run(0, S("assert"), S("driver_pointer"), S("missing"));
            run(0, S("type"), S("field"), S("live"));
            run(0, S("key"), S("!"));
            run(0, S("assert"), S("driver_pointer"));
            run(1, S("click"), S("interrupt"));
            run(0, S("wait"), S("--user-idle"));
            run(0, S("assert"), S("driver_status.label"), S("=="), S("Observing"));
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
            run(1, S("wait"), S("--frames"), S("1"));
            run(1, S("prefer"), S("theme"), S("light"));
            run(1, S("resize"), S("640x480"));
            run(1, S("reload"));
            run(0, S("assert"), S("approved_once"));
            run(0, S("click"), S("stop_sharing"));
            run(2, S("query"), S("field"));
            run(0, S("detach"));
            run(0, S("attach"), pid);
            run(0, S("assert"), S("driver_pointer"), S("missing"));
            run(0, S("assert"), S("field.value"), S("=="), S("live!"));
            run(0, S("stop"));
        }
        int exit = -1;
        Expect(Platform::WaitForExit(child, 0, &exit) == Platform::Result::Timeout, "stop leaves window open");
        FileSystem::WriteEntireFileAtomic(finish, "1", 1);
        if (!Expect(Platform::WaitForExit(child, 5000, &exit) == Platform::Result::Success, "window exits")) Platform::Terminate(child);
        Platform::Release(&child);
        Expect(exit == 0, "clean shutdown");
        {
            SArenaTemp scratch = SArena_BeginScratch();
            byte* data = nullptr;
            u64 length = 0;
            Expect(FileSystem::ReadEntireFile(output, scratch.Arena, &data, &length, 1 << 20)
                && strstr((const char*)data, "authorization_denied") && strstr((const char*)data, "authorization_expired")
                && !strstr((const char*)data, "grant"), "denial, revocation and private grants");
            SArena_EndScratch(scratch);
        }
        if (LoopTest::g_failures)
        {
            SArenaTemp scratch = SArena_BeginScratch();
            byte* data = nullptr;
            u64 length = 0;
            if (FileSystem::ReadEntireFile(output, scratch.Arena, &data, &length, 1 << 20)) printf("%.*s", (int)length, (const char*)data);
            SArena_EndScratch(scratch);
        }
    }
}

int main(int argc, char** argv)
{
    SArena* arena = SArena_Create();
    const auto args = Harness::Platform::ReadArguments(arena, argc, argv);
    int result = 0;
    if (args.Count > 1 && !SStr_Compare(args.Values[1], S("--harness")))
        result = Entry::Run(WindowConfig, args.Count, args.Values);
    else if (args.Count == 3 && !SStr_Compare(args.Values[1], S("--window")))
    {
        g_directory = args.Values[2];
        result = Entry::Run(WindowConfig, args.Count, args.Values);
    }
    else
    {
        Session_BusyOffscreenApp_RetainsSessionForStop(args.Values[0]);
        Window_Attach_DrivesAndLeavesRunning(args.Values[0]);
        result = LoopTest::g_failures ? 1 : 0;
    }
    SArena_Release(arena);
    return result;
}
