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
    const char* seed = nullptr;
    if (!LoopTest::ReadOption(argc, argv, "--only", only) || !LoopTest::ReadOption(argc, argv, "--seed", seed)) return 1;
    if (seed) UiTests::g_seed = strtoull(seed, nullptr, 10);
    Host::InitializeProcess({ S("LoopUIUiTests"), nullptr, nullptr, true });
    const int result = LoopTest::RunCases(UiTests::c_tests, only);
    Host::ShutdownProcess();
    return result;
}
