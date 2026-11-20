#include "loopui/pch.h"
#include "loopui/core/json.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// The core library's values: JSON numbers and nesting, string literals and formatting. The ways
// these fail loudly are in crash_tests.cpp.
namespace
{
    SArena g_arena = {};
    int g_failed = 0;
    int g_count = 0;

    void Expect(bool condition, const char* what)
    {
        ++g_count;
        if (condition) return;
        ++g_failed;
        printf("FAIL %s\n", what);
    }

    const SChar* Wide(const char* text)
    {
        const u32 length = (u32)strlen(text);
        auto* wide = (SChar*)SArena_Alloc(&g_arena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
        for (u32 i = 0; i < length; i++) wide[i] = (SChar)(u8)text[i];
        wide[length] = 0;
        return wide;
    }

    bool Parse(const char* text, Json::Value* out)
    {
        bool ok = false;
        const SChar* wide = Wide(text);
        *out = Json::Parse(&g_arena, wide, SStr_Length(wide), &ok);
        return ok;
    }

    bool ParsesTo(const char* text, f64 expected)
    {
        Json::Value value;
        return Parse(text, &value) && Json::IsNumber(&value) && value.NumberValue == expected;
    }

    bool Writes(f64 number, const SChar* expected)
    {
        const SChar* text = Json::Serialize(&g_arena, Json::MakeNumber(number), false);
        return SStr_Compare(text, expected) == 0;
    }

    // A number holding these bits, built straight in the value's memory, as arithmetic in an app
    // would leave it: under finite-math-only, a NaN or an infinity passed as an f64 is undefined.
    Json::Value NumberFromBits(u64 bits)
    {
        Json::Value value = Json::MakeNumber(0.0);
        memcpy(&value.NumberValue, &bits, sizeof(bits));
        return value;
    }

    // Release builds use fast math but keep NaN and infinity. Under finite-math-only these fold to
    // constants: a NaN would read as a number and an infinity as finite.
    void FloatingPointKeepsNaN()
    {
        const Json::Value nan = NumberFromBits(0x7FF8000000000000ull);
        const Json::Value infinity = NumberFromBits(0x7FF0000000000000ull);
        volatile f64 zero = 0.0;
        Expect(std::isnan(nan.NumberValue), "isnan holds for a NaN in this build");
        Expect(!std::isfinite(infinity.NumberValue), "isfinite is false for infinity in this build");
        Expect(std::isnan(zero / zero), "0/0 is NaN in this build");

        // Reciprocal math would make this 103 * 0.001, which is 0.10300000000000001.
        volatile f64 millis = 103.0;
        Expect(millis / 1000.0 == 0.103, "a division by a constant rounds as written in this build");
    }

    bool WritesNull(u64 bits)
    {
        const SChar* text = Json::Serialize(&g_arena, NumberFromBits(bits), false);
        return SStr_Compare(text, S("null")) == 0;
    }

    // Writing a number and reading it back gives the same double.
    bool RoundTrips(f64 number)
    {
        const SChar* text = Json::Serialize(&g_arena, Json::MakeNumber(number), false);
        bool ok = false;
        const Json::Value back = Json::Parse(&g_arena, text, SStr_Length(text), &ok);
        return ok && Json::IsNumber(&back) && back.NumberValue == number;
    }

    void Nested(char open, char close, u32 depth, char* out)
    {
        for (u32 i = 0; i < depth; i++) out[i] = open;
        for (u32 i = 0; i < depth; i++) out[depth + i] = close;
        out[2 * depth] = 0;
    }

    void JsonNumbers()
    {
        // Each must read as the double its C++ literal is, as the app holding it does.
        Expect(ParsesTo("0.3", 0.3), "0.3 parses to the nearest double");
        Expect(ParsesTo("0.57", 0.57), "0.57 parses to the nearest double");
        Expect(ParsesTo("0.7", 0.7), "0.7 parses to the nearest double");
        Expect(ParsesTo("0.702", 0.702), "0.702 parses to the nearest double");
        Expect(ParsesTo("1.15", 1.15), "1.15 parses to the nearest double");
        Expect(ParsesTo("-2.5e3", -2500.0), "-2.5e3");
        Expect(ParsesTo("1E-7", 1e-7), "1E-7");
        Expect(ParsesTo("123456789.123456789", 123456789.123456789), "a long fraction");
        Expect(ParsesTo("0.30000000000000004", 0.30000000000000004), "the double after 0.3");
        Json::Value value;
        Expect(!Parse("01", &value), "a leading zero is rejected");
        Expect(!Parse("1.", &value), "a fraction with no digits is rejected");
        Expect(!Parse("1e", &value), "an exponent with no digits is rejected");
        Expect(!Parse("-", &value), "a lone minus is rejected");

        Expect(Writes(0.57, S("0.57")), "0.57 is written as 0.57");
        Expect(Writes(1731860000000.0, S("1731860000000")), "a timestamp keeps all its digits");
        Expect(Writes(-42.0, S("-42")), "a negative whole number");
        Expect(WritesNull(0x7FF8000000000000ull), "NaN is written as null");
        Expect(WritesNull(0x7FF0000000000000ull), "infinity is written as null");
        Expect(WritesNull(0xFFF0000000000000ull), "minus infinity is written as null");
        Expect(RoundTrips(3.141592653589793), "pi round-trips");
        Expect(RoundTrips(0.1 + 0.2), "0.1 + 0.2 round-trips");
        Expect(RoundTrips(1e300), "1e300 round-trips");
        Expect(RoundTrips(5e-324), "the smallest double round-trips");
        Expect(RoundTrips(9007199254740993.0 * 4), "a whole number past 2^53 round-trips");

        // A whole document with a NaN in it still parses after writing.
        Json::Value object = Json::MakeObject(&g_arena, 4);
        Json::ObjectSet(&g_arena, &object, S("nan"), NumberFromBits(0x7FF8000000000000ull));
        const SChar* text = Json::Serialize(&g_arena, object, false);
        bool ok = false;
        Json::Parse(&g_arena, text, SStr_Length(text), &ok);
        Expect(ok, "a document holding NaN reads back");
    }

    void JsonDepth()
    {
        static char text[2 * 5000 + 1];
        Json::Value value;
        Nested('[', ']', 256, text);
        Expect(Parse(text, &value), "256 nested arrays parse");
        Nested('[', ']', 257, text);
        Expect(!Parse(text, &value), "257 nested arrays fail to parse");
        Nested('[', ']', 5000, text);
        Expect(!Parse(text, &value), "5000 nested arrays fail without overflowing the stack");
        // Objects count towards the same depth.
        char objects[] = "{\"a\":{\"a\":[1,{\"a\":2}]}}";
        Expect(Parse(objects, &value), "mixed nesting parses");
    }

    u32 AsUInt(f64 number)
    {
        const Json::Value value = Json::MakeNumber(number);
        return Json::AsUInt(&value, 7);
    }

    void JsonAsUInt()
    {
        Expect(AsUInt(42.9) == 42, "AsUInt drops a fraction");
        Expect(AsUInt(-1.0) == 7, "AsUInt of a negative gives the fallback");
        Expect(AsUInt(5e9) == 7, "AsUInt of a too-large number gives the fallback");
        const Json::Value nan = NumberFromBits(0x7FF8000000000000ull);
        Expect(Json::AsUInt(&nan, 7) == 7, "AsUInt of NaN gives the fallback");
        Expect(AsUInt(4294967295.0) == 4294967295u, "AsUInt of the largest u32");
    }

    // SString_Literal takes an array, and so the literal's real length; a pointer doesn't compile.
    template <typename T> constexpr bool c_literalTakes = requires(SArena* arena, T text) { SString_Literal(arena, text); };
    static_assert(c_literalTakes<const SChar (&)[4]>, "SString_Literal takes an array");
    static_assert(!c_literalTakes<const SChar*>, "SString_Literal must not take a pointer");

    void Strings()
    {
        const SString settings = SString_Literal(&g_arena, S("Settings"));
        Expect(SString_Length(settings) == 8 && SStr_Compare(SString_Cstr(settings), S("Settings")) == 0, "SString_Literal copies the whole literal");
        const SString one = SString_Literal(&g_arena, S("A"));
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

#if !defined(_DEBUG)
    // A release build marks an argument that doesn't match its conversion, reads it as what it is
    // and carries on with the rest; a debug build fails, as crash_tests.cpp checks.
    void ReleaseFormatMarkers()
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

    // Colours in hex take CSS's byte order: alpha last.
    void Colors()
    {
        static_assert(Color(0x336699) == Color(0x33, 0x66, 0x99, 0xFF), "Color(0xRRGGBB) is opaque RGB");
        static_assert(Color::Rgb(0x336699) == Color(0x33, 0x66, 0x99, 0xFF), "Color::Rgb reads RRGGBB");
        static_assert(Color::Rgba(0xFF000080) == Color(0xFF, 0x00, 0x00, 0x80), "Color::Rgba reads RRGGBBAA, alpha last");
        static_assert(Color::Rgba(0x00FF00FF) == Color(0x00, 0xFF, 0x00, 0xFF), "Color::Rgba keeps a leading zero red");
        Expect(true, "colour hex order (checked at compile time)");
    }
}

int main(int, char**)
{
    g_arena = SArena_Make();
    Colors();
    JsonNumbers();
    FloatingPointKeepsNaN();
    JsonDepth();
    JsonAsUInt();
    Strings();
#if !defined(_DEBUG)
    ReleaseFormatMarkers();
#endif
    printf("%s Core: %d of %d checks failed\n", g_failed ? "FAIL" : "pass", g_failed, g_count);
    return g_failed ? 1 : 0;
}
