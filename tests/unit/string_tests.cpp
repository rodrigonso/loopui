#include "tests/unit/support.h"

namespace UnitTests
{
    template <typename T> constexpr bool c_literalTakes = requires(SArena* arena, T text) { SString_Literal(arena, text); };
    static_assert(c_literalTakes<const SChar (&)[4]>, "SString_Literal takes an array");
    static_assert(!c_literalTakes<const SChar*>, "SString_Literal must not take a pointer");

    void String_LiteralsAndFormatting_RespectLengthsAndBufferCapacity()
    {
        const SString settings = SString_Literal(g_arena, S("Settings"));
        Expect(SString_Length(settings) == 8 && SStr_Compare(SString_Cstr(settings), S("Settings")) == 0, "SString_Literal copies the whole literal");
        const SString one = SString_Literal(g_arena, S("A"));
        Expect(SString_Length(one) == 1, "SString_Literal of one character");

        SChar buffer[64];
        SStr_Format(buffer, S("[%hs]"), "h\xC3\xA9llo \xF0\x9F\x98\x80");
        Expect(SStr_Compare(buffer, S("[héllo \U0001F600]")) == 0, "%hs decodes UTF-8");
        SStr_Format(buffer, S("[%s|%hs]"), S("wide"), (const char*)nullptr);
        Expect(SStr_Compare(buffer, S("[wide|(null)]")) == 0, "%s and a null %hs");
        SStr_Format(buffer, S("%d %u %lld %zu %.2f %c %x"), -3, 4u, (i64)-5, (size_t)6, 1.5f, (SChar)u'Z', 255);
        Expect(SStr_Compare(buffer, S("-3 4 -5 6 1.50 Z ff")) == 0, "numbers of each size");
        SStr_Format(buffer, S("100%%"));
        Expect(SStr_Compare(buffer, S("100%")) == 0, "%% takes no argument");

        SChar small[6];
        const u32 written = SStr_Format(small, S("%hs"), "abcdefgh");
        Expect(written == 5 && SStr_Compare(small, S("abcde")) == 0, "%hs truncates to the buffer");
    }

    void String_Growth_KeepsCharacterStorageStable()
    {
        const SString str = SString_MakeGrowable(4, 64 * 1024);
        const SStringData* data = str.Data;
        const u32 most = (u32)((64 * 1024 - sizeof(SStringData)) / sizeof(SChar));
        Expect((const u8*)data->OwnedArena < (const u8*)data && (const void*)data == data->OwnedArena->Base, "the header leads the reservation");

        Expect(SString_Reserve(str, most) && data->Capacity == most, "a growable string fills its whole reservation");
        Expect(!SString_Reserve(str, most + 1), "and no further");
        for (u32 i = 0; i + 1 < most; i++) SString_InsertChar(str, i, (SChar)(u'a' + i % 26));
        Expect(str.Data == data && SString_Length(str) == most - 1 && SString_Cstr(str)[most - 2] == (SChar)(u'a' + (most - 2) % 26),
            "its characters never move");
        SString_Release(str);
    }

#if !defined(_DEBUG)
    void Format_ReleaseArgumentMismatch_EmitsMarkersAndContinues()
    {
        SChar buffer[128];
        SStr_Format(buffer, S("[%s] %d"), "utf8", 7);
        Expect(SStr_Compare(buffer, S("[<%s got a const char*>] 7")) == 0, "a char* for %s is marked");
        SStr_Format(buffer, S("%d|%s"), (i64)1, S("after"));
        Expect(SStr_Compare(buffer, S("<%d got a 64-bit integer>|after")) == 0, "a 64-bit integer for %d is marked and skipped");
        SStr_Format(buffer, S("%f %u"), 2);
        Expect(SStr_Compare(buffer, S("<%f got a 32-bit integer> <%u missing>")) == 0, "a missing argument is marked");
        SStr_Format(buffer, S("%u"), 1u, 2u);
        Expect(SStr_Compare(buffer, S("1")) == 0, "an extra argument is left unread");
    }
#endif
}
