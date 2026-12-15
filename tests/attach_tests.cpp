#include "tests/test_common.h"
#include "loopui/automation/app_internal.h"
#include "loopui/host/host.h"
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
    u64 g_clickedAt = 0;

    Host::Config WindowConfig()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIAttachTests");
        config.AppDataDirectory = g_directory;
        config.Automation = Host::AutomationMode::Attach;
        config.Driven = [](bool driven) { g_driven = driven; };
        config.Initialize = [](SArena*, SArena*, const SChar*) { g_field = UI::TextInput::MakeState(100); };
        config.Build = []
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("panel"), UI::ElementOptions{}.Column().Gap(8).Padding(UI::Padding(UI::Sp(60))));
            UI::TextInput::Build(S("field"), g_field, UI::TextInput::Options{}.Width(UI::SizePixels(220)));
            if (UI::Button::Build(S("action"), SString_Literal(frame, S("Click"))).Activated())
            {
                g_clickedAt = UI::GetFrameTimeUs();
                UI::RequestFrameAfter(100000);
            }
            if (g_clickedAt && UI::GetFrameTimeUs() >= g_clickedAt + 100000) UI::Text(S("done"), SString_Literal(frame, S("Done")));
            if (g_driven && !UI::IsAutomated()) UI::Text(S("driven"), SString_Literal(frame, S("Attached")));
            UI::EndContainer();
            if (FileSystem::Exists(FileSystem::JoinPath(frame, g_directory, S("finish")))) Host::RequestShutdown();
            UI::RequestFrameAfter(500000);
        };
        config.Shutdown = [] { UI::TextInput::ReleaseState(g_field); };
        return config;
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
        if (run(0, S("attach"), pid))
        {
            run(0, S("assert"), S("driven"));
            run(2, S("attach"), pid);
            run(2, S("start"), S("--no-build"));
            run(0, S("status"));
            run(0, S("type"), S("field"), S("live"));
            run(0, S("key"), S("!"));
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
            run(0, S("detach"));
            run(0, S("attach"), pid);
            run(0, S("assert"), S("field.value"), S("=="), S("live!"));
            run(0, S("stop"));
        }
        int exit = -1;
        Expect(Platform::WaitForExit(child, 0, &exit) == Platform::Result::Timeout, "stop leaves window open");
        FileSystem::WriteEntireFileAtomic(finish, "1", 1);
        if (!Expect(Platform::WaitForExit(child, 5000, &exit) == Platform::Result::Success, "window exits")) Platform::Terminate(child);
        Platform::Release(&child);
        Expect(exit == 0, "clean shutdown");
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
    if (args.Count == 3 && !SStr_Compare(args.Values[1], S("--window")))
    {
        g_directory = args.Values[2];
        result = Automation::RunApp(WindowConfig, args.Count, args.Values);
    }
    else
    {
        Window_Attach_DrivesAndLeavesRunning(args.Values[0]);
        result = LoopTest::g_failures ? 1 : 0;
    }
    SArena_Release(arena);
    return result;
}
