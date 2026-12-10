#include "tests/test_common.h"

void RunCoreTests();
void RunRuntimeTests();
int RunHeadlessTests(const SChar* dataDir);
int RunHttpTests(const SChar* dataDir);

namespace
{
    const SChar* g_self = nullptr;

    void RunChildSuite(const SChar* flag, const char* label)
    {
        LoopTest::TempDir dir(flag + 2);
        LoopTest::Expect(dir.Ready, "create temp directory for child suite");
        if (!dir.Ready) return;

        SChar output[FileSystem::MaxPathLength];
        dir.Join(S("output.txt"), output, FileSystem::MaxPathLength);

        const SChar* args[] = { g_self, flag, dir.Path };
        Harness::Platform::Process process = {};
        int exitCode = 1;
        const bool launched = Harness::Platform::Launch(args, 3, output, &process);
        LoopTest::Expect(launched, label);
        if (!launched) return;

        const bool exited = Harness::Platform::WaitForExit(process, 60000, &exitCode) == Harness::Platform::Result::Success;
        if (!exited) Harness::Platform::Terminate(process);
        Harness::Platform::Release(&process);

        if (!exited || exitCode != 0)
        {
            SArena* scratch = SArena_Create({ .Name = "child output" });
            byte* bytes = nullptr;
            u64 size = 0;
            if (FileSystem::ReadEntireFile(output, scratch, &bytes, &size, 1024 * 1024) && size > 0)
                printf("%.*s\n", (int)size, (const char*)bytes);
            SArena_Release(scratch);
        }
        LoopTest::Expect(exited && exitCode == 0, label);
    }

    void HeadlessSuite() { RunChildSuite(S("--headless"), "Headless suite exited cleanly"); }
    void HttpSuite() { RunChildSuite(S("--http"), "Http suite exited cleanly"); }

    constexpr LoopTest::Case c_suites[] = {
        { "Core", RunCoreTests },
        { "Runtime", RunRuntimeTests },
        { "Headless", HeadlessSuite },
        { "Http", HttpSuite },
    };
}

int main(int argc, char** argv)
{
    SArena* arena = SArena_Create({ .Name = "unit tests" });
    const auto arguments = Harness::Platform::ReadArguments(arena, argc, argv);
    g_self = arguments.Count > 0 ? arguments.Values[0] : S("");

    if (arguments.Count >= 3 && !SStr_Compare(arguments.Values[1], S("--headless")))
        return RunHeadlessTests(arguments.Values[2]);
    if (arguments.Count >= 3 && !SStr_Compare(arguments.Values[1], S("--http")))
        return RunHttpTests(arguments.Values[2]);

    const char* only = nullptr;
    for (int i = 1; i + 1 < argc; ++i)
        if (!strcmp(argv[i], "--only")) only = argv[i + 1];

    const int result = LoopTest::RunCases(c_suites, (u32)(sizeof(c_suites) / sizeof(c_suites[0])), only);
    SArena_Release(arena);
    return result;
}
