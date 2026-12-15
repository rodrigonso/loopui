#include "tests/unit/support.h"
#include "loopui/core/json.h"
#include <math.h>

namespace UnitTests
{
    static bool Parse(const char* text, Json::Value* out)
    {
        bool ok = false;
        const SChar* wide = LoopTest::Wide(g_arena, text);
        *out = Json::Parse(g_arena, wide, SStr_Length(wide), &ok);
        return ok;
    }

    static bool ParsesTo(const char* text, f64 expected)
    {
        Json::Value value;
        return Parse(text, &value) && Json::IsNumber(&value) && value.NumberValue == expected;
    }

    static bool Writes(const Json::Value& value, const SChar* expected)
    {
        return SStr_Compare(Json::Serialize(g_arena, value, false), expected) == 0;
    }

    static Json::Value NumberFromBits(u64 bits)
    {
        Json::Value value = Json::MakeNumber(0.0);
        memcpy(&value.NumberValue, &bits, sizeof(bits));
        return value;
    }

    void FloatingPoint_OptimizedArithmetic_PreservesNonFiniteValuesAndRounding()
    {
        const Json::Value nan = NumberFromBits(0x7FF8000000000000ull);
        const Json::Value infinity = NumberFromBits(0x7FF0000000000000ull);
        volatile f64 zero = 0.0;
        Expect(std::isnan(nan.NumberValue), "isnan holds for a NaN in this build");
        Expect(!std::isfinite(infinity.NumberValue), "isfinite is false for infinity in this build");
        Expect(std::isnan(zero / zero), "0/0 is NaN in this build");

        volatile f64 millis = 103.0;
        Expect(millis / 1000.0 == 0.103, "a division by a constant rounds as written in this build");
    }

    static bool RoundTrips(f64 number)
    {
        const SChar* text = Json::Serialize(g_arena, Json::MakeNumber(number), false);
        bool ok = false;
        const Json::Value back = Json::Parse(g_arena, text, SStr_Length(text), &ok);
        return ok && Json::IsNumber(&back) && back.NumberValue == number;
    }

    void JsonNumbers_Parsing_RejectsMalformedLiteralsAndRoundsFractions()
    {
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
    }

    void JsonNumbers_Serialization_RoundTripsFiniteValuesAndWritesNullForNonFinite()
    {
        Expect(Writes(Json::MakeNumber(0.57), S("0.57")), "0.57 is written as 0.57");
        Expect(Writes(Json::MakeNumber(1731860000000.0), S("1731860000000")), "a timestamp keeps all its digits");
        Expect(Writes(Json::MakeNumber(-42.0), S("-42")), "a negative whole number");
        Expect(Writes(NumberFromBits(0x7FF8000000000000ull), S("null")), "NaN is written as null");
        Expect(Writes(NumberFromBits(0x7FF0000000000000ull), S("null")), "infinity is written as null");
        Expect(Writes(NumberFromBits(0xFFF0000000000000ull), S("null")), "minus infinity is written as null");
        Expect(RoundTrips(3.141592653589793), "pi round-trips");
        Expect(RoundTrips(0.1 + 0.2), "0.1 + 0.2 round-trips");
        Expect(RoundTrips(1e300), "1e300 round-trips");
        Expect(RoundTrips(5e-324), "the smallest double round-trips");
        Expect(RoundTrips(9007199254740993.0 * 4), "a whole number past 2^53 round-trips");

        Json::Value object = Json::MakeObject(g_arena, 4);
        Json::ObjectSet(g_arena, &object, S("nan"), NumberFromBits(0x7FF8000000000000ull));
        const SChar* text = Json::Serialize(g_arena, object, false);
        bool ok = false;
        Json::Parse(g_arena, text, SStr_Length(text), &ok);
        Expect(ok, "a document holding NaN reads back");
    }

    void Json_DeepNesting_RejectsInputsBeyondDepthLimit()
    {
        Json::Value value;
        auto parseArrays = [&](u32 depth)
        {
            auto* text = SArena_PushArrayRaw<char>(g_arena, 2 * depth + 1);
            memset(text, '[', depth);
            memset(text + depth, ']', depth);
            text[2 * depth] = 0;
            return Parse(text, &value);
        };
        Expect(parseArrays(256), "256 nested arrays parse");
        Expect(!parseArrays(257), "257 nested arrays fail to parse");
        Expect(!parseArrays(5000), "5000 nested arrays fail without overflowing the stack");
        Expect(Parse("{\"a\":{\"a\":[1,{\"a\":2}]}}", &value), "mixed nesting parses");
    }

    static u32 AsUInt(f64 number)
    {
        const Json::Value value = Json::MakeNumber(number);
        return Json::AsUInt(&value, 7);
    }

    void Json_UIntConversion_UsesFallbackForOutOfRangeValues()
    {
        Expect(AsUInt(42.9) == 42, "AsUInt drops a fraction");
        Expect(AsUInt(-1.0) == 7, "AsUInt of a negative gives the fallback");
        Expect(AsUInt(5e9) == 7, "AsUInt of a too-large number gives the fallback");
        const Json::Value nan = NumberFromBits(0x7FF8000000000000ull);
        Expect(Json::AsUInt(&nan, 7) == 7, "AsUInt of NaN gives the fallback");
        Expect(AsUInt(4294967295.0) == 4294967295u, "AsUInt of the largest u32");
    }

    void Json_MissingMembers_ReturnTypedFallbacks()
    {
        Json::Value object;
        Expect(Parse("{\"on\":true,\"count\":3,\"name\":\"a\",\"child\":{\"x\":1}}", &object), "an object parses");
        Expect(Json::AsBool(Json::Get(&object, S("on"))), "AsBool reads a member");
        Expect(Json::AsBool(Json::Get(&object, S("missing")), true), "AsBool of a missing member gives the fallback");
        Expect(Json::AsUInt(Json::Get(&object, S("missing")), 9) == 9, "AsUInt of a missing member gives the fallback");
        Expect(SStr_Compare(Json::AsString(Json::Get(&object, S("missing")), S("none")), S("none")) == 0,
            "AsString of a missing member gives the fallback");
        Expect(Json::Get(Json::Get(&object, S("missing")), S("x")) == nullptr, "Get on a missing member gives null");
        Expect(Json::AsUInt(Json::Get(Json::Get(&object, S("child")), S("x"))) == 1, "a nested member reads in one expression");
        Expect(!Json::IsNull(nullptr) && !Json::IsObject(nullptr) && !Json::IsString(nullptr), "a missing value has no type");
    }

    void Json_ByteOrderMarkAndEmbeddedNull_ParsesCompleteKeys()
    {
        Json::Value value;
        const SChar bom[] = { 0xFEFF, u'{', u'"', u'a', u'"', u':', u'1', u'}', 0 };
        bool ok = false;
        value = Json::Parse(g_arena, bom, SStr_Length(bom), &ok);
        Expect(ok && Json::AsUInt(Json::Get(&value, S("a"))) == 1, "a leading byte-order mark is skipped");
        Expect(!Parse("   ", &value), "a document of only whitespace is rejected");

        Expect(Parse("{\"a\\u0000b\":1,\"a\":2}", &value), "a key holding \\u0000 parses");
        Expect(Json::AsUInt(Json::Get(&value, S("a"))) == 2, "Get matches the whole key, not a prefix before \\u0000");
    }

    void Json_ManyEmptyObjects_BoundsArenaUsage()
    {
        constexpr u32 count = 10000;
        constexpr u32 length = 3 * count + 1;
        auto* text = SArena_PushArray<SChar>(g_arena, length + 1);
        text[0] = u'[';
        for (u32 i = 0; i < count; ++i) memcpy(text + 1 + 3 * i, S("{},"), 3 * sizeof(SChar));
        text[length - 1] = u']';
        SArena* parsed = SArena_Create({ .Name = "json empties" });
        bool ok = false;
        Json::Parse(parsed, text, length, &ok);
        Expect(ok && parsed->Used < (size_t)length * 32, "empty objects cost no more than their parent's slots");
        SArena_Release(parsed);
    }
}
