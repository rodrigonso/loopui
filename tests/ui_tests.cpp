#include "tests/ui/support.h"
#include <stdlib.h>

namespace UiTests
{
#define UI_TEST(name) void name();
#include "tests/ui/cases.inc"
#undef UI_TEST

    constexpr LoopTest::Case c_tests[] = {
#define UI_TEST(name) { #name, name },
#include "tests/ui/cases.inc"
#undef UI_TEST
    };
}

int main(int argc, char** argv)
{
    const char* only = nullptr;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (!strcmp(argv[i], "--seed")) UiTests::g_seed = strtoull(argv[i + 1], nullptr, 10);
        else if (!strcmp(argv[i], "--only")) only = argv[i + 1];
    }
    Host::InitializeProcess({ S("LoopUIUiTests"), nullptr, nullptr, true });
    const int result = LoopTest::RunCases(UiTests::c_tests, (u32)(sizeof(UiTests::c_tests) / sizeof(UiTests::c_tests[0])), only);
    Host::ShutdownProcess();
    return result;
}
