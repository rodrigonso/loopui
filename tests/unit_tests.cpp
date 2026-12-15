#include "tests/unit/support.h"

int RunHeadlessTests(const SChar* dataDir);
int RunHttpTests(const SChar* dataDir);

namespace UnitTests
{
#define UNIT_TEST(suite, name) void name();
#include "tests/unit/cases.inc"
#undef UNIT_TEST

    const SChar* g_self = nullptr;

    void RunChildSuite(const SChar* flag)
    {
        LoopTest::TempDir dir(flag + 2);
        SChar output[FileSystem::MaxPathLength];
        if (!Expect(dir.Ready && dir.Join(S("output.txt"), output, FileSystem::MaxPathLength), "create output path for child suite")) return;

        const SChar* args[] = { g_self, flag, dir.Path };
        int exitCode = 1;
        if (LoopTest::RunChild(args, output, &exitCode) && Expect(exitCode == 0, "child suite exited cleanly")) return;
        byte* bytes = nullptr;
        u64 size = 0;
        if (FileSystem::ReadEntireFile(output, g_arena, &bytes, &size, 1024 * 1024) && size > 0)
            printf("%.*s\n", (int)size, (const char*)bytes);
    }

    constexpr LoopTest::Case c_tests[] = {
#define UNIT_TEST(suite, name) { #name, name, #suite },
#include "tests/unit/cases.inc"
#undef UNIT_TEST
        { "Headless_TaskCancellation_DrainsWorkBeforeShutdown", [] { RunChildSuite(S("--headless")); } },
        { "Http_LoopbackRequests_DeliverResponsesAndDrainCallbacks", [] { RunChildSuite(S("--http")); } },
    };
}

int main(int argc, char** argv)
{
    using namespace UnitTests;
    const char* only = nullptr;
    if (!LoopTest::ReadOption(argc, argv, "--only", only)) return 1;
    g_arena = SArena_Create({ .Name = "unit tests" });
    const auto arguments = Harness::Platform::ReadArguments(g_arena, argc, argv);
    g_self = arguments.Count > 0 ? arguments.Values[0] : S("");

    int result;
    if (arguments.Count >= 3 && !SStr_Compare(arguments.Values[1], S("--headless")))
        result = RunHeadlessTests(arguments.Values[2]);
    else if (arguments.Count >= 3 && !SStr_Compare(arguments.Values[1], S("--http")))
        result = RunHttpTests(arguments.Values[2]);
    else
        result = LoopTest::RunCases(c_tests, only);

    SArena_Release(g_arena);
    return result;
}
