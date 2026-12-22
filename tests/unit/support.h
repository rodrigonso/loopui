#pragma once

#include "tests/test_common.h"

namespace UnitTests
{
    using LoopTest::Expect;
    inline SArena* g_arena = nullptr;

    inline void ExpectText(const SChar* actual, const SChar* expected)
    {
        if (Expect(SStr_Compare(actual, expected) == 0, "the text is as expected")) return;
        char text[1024];
        SStr_ToUtf8(expected, SStr_Length(expected) + 1, text, sizeof(text));
        printf("--- expected\n%s\n", text);
        SStr_ToUtf8(actual, SStr_Length(actual) + 1, text, sizeof(text));
        printf("--- actual\n%s\n", text);
    }
}
