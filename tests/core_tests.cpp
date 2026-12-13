#include "tests/test_common.h"
#include "loopui/core/json.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/types/spool.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/internal/id_table.h"
#include "loopui/ui/components/composites/pickers/color_picker.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/layout.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/platform/renderer/path_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <thread>

namespace
{
    using LoopTest::Expect;
    SArena* g_arena = nullptr;

    const SChar* Wide(const char* text) { return LoopTest::Wide(g_arena, text); }

    bool Parse(const char* text, Json::Value* out)
    {
        bool ok = false;
        const SChar* wide = Wide(text);
        *out = Json::Parse(g_arena, wide, SStr_Length(wide), &ok);
        return ok;
    }

    bool ParsesTo(const char* text, f64 expected)
    {
        Json::Value value;
        return Parse(text, &value) && Json::IsNumber(&value) && value.NumberValue == expected;
    }

    bool Writes(f64 number, const SChar* expected)
    {
        const SChar* text = Json::Serialize(g_arena, Json::MakeNumber(number), false);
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
        const SChar* text = Json::Serialize(g_arena, NumberFromBits(bits), false);
        return SStr_Compare(text, S("null")) == 0;
    }

    bool RoundTrips(f64 number)
    {
        const SChar* text = Json::Serialize(g_arena, Json::MakeNumber(number), false);
        bool ok = false;
        const Json::Value back = Json::Parse(g_arena, text, SStr_Length(text), &ok);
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

        Json::Value object = Json::MakeObject(g_arena, 4);
        Json::ObjectSet(g_arena, &object, S("nan"), NumberFromBits(0x7FF8000000000000ull));
        const SChar* text = Json::Serialize(g_arena, object, false);
        bool ok = false;
        Json::Parse(g_arena, text, SStr_Length(text), &ok);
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

    void JsonMissingMembers()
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

    void JsonEdges()
    {
        Json::Value value;
        const SChar bom[] = { 0xFEFF, u'{', u'"', u'a', u'"', u':', u'1', u'}', 0 };
        bool ok = false;
        value = Json::Parse(g_arena, bom, SStr_Length(bom), &ok);
        Expect(ok && Json::AsUInt(Json::Get(&value, S("a"))) == 1, "a leading byte-order mark is skipped");
        Expect(!Parse("   ", &value), "a document of only whitespace is rejected");

        Expect(Parse("{\"a\\u0000b\":1,\"a\":2}", &value), "a key holding \\u0000 parses");
        Expect(Json::AsUInt(Json::Get(&value, S("a"))) == 2, "Get matches the whole key, not a prefix before \\u0000");

        constexpr u32 count = 10000;
        static char empties[3 * count + 2];
        u32 n = 0;
        empties[n++] = '[';
        for (u32 i = 0; i < count; i++)
        {
            empties[n++] = '{';
            empties[n++] = '}';
            empties[n++] = ',';
        }
        empties[n - 1] = ']';
        empties[n] = 0;
        const SChar* wide = Wide(empties);
        SArena* parsed = SArena_Create({ .Name = "json empties" });
        Json::Parse(parsed, wide, n, &ok);
        Expect(ok && parsed->Used < (size_t)n * 32, "empty objects cost no more than their parent's slots");
        SArena_Release(parsed);
    }

    template <typename T> constexpr bool c_literalTakes = requires(SArena* arena, T text) { SString_Literal(arena, text); };
    static_assert(c_literalTakes<const SChar (&)[4]>, "SString_Literal takes an array");
    static_assert(!c_literalTakes<const SChar*>, "SString_Literal must not take a pointer");

    void Strings()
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

    void GrowableStrings()
    {
        // The string is the only allocation in its arena, whose header page leads the reservation.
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

    void Arrays()
    {
        SArray<u32> items = SArray_Make<u32>(g_arena, 4);
        for (u32 i = 0; i < 5; i++) SArray_Push(&items, i);
        SArray_RemoveAt(&items, 1);
        Expect(items.Count == 4 && items.Data[0] == 0 && items.Data[1] == 2 && items.Data[2] == 3 && items.Data[3] == 4,
            "SArray_RemoveAt keeps the order");
        SArray_RemoveAt(&items, 3);
        Expect(items.Count == 3 && items.Data[2] == 3, "SArray_RemoveAt of the last item");
        SArray_SwapRemove(&items, 0);
        Expect(items.Count == 2 && items.Data[0] == 3 && items.Data[1] == 2, "SArray_SwapRemove moves the last item into the hole");

        SArena* arena = SArena_Create({ .Name = "arrays" });
        SArray<u32> top = SArray_Make<u32>(arena, 4);
        u32* before = top.Data;
        for (u32 i = 0; i < 100; i++) SArray_Push(&top, i);
        Expect(top.Data == before && arena->Used == top.Capacity * sizeof(u32), "the last array in an arena grows in place");
        SArena_PushArray<u8>(arena, 1);
        for (u32 i = 0; i < 100; i++) SArray_Push(&top, i);
        Expect(top.Data != before && top.Data[150] == 50, "an array with something after it moves, keeping its items");
        SArena_Release(arena);

        SArray<u64> owned = SArray_MakeOwned<u64>(4, "owned array");
        u64* start = owned.Data;
        for (u64 i = 0; i < 100000; i++) SArray_Push(&owned, i);
        const size_t grown = owned.OwnedArena->Committed;
        owned.Count = 10;
        SArray_ShrinkOwned(&owned, 16);
        Expect(owned.Data == start && owned.Data[9] == 9 && owned.OwnedArena->Committed < grown, "an owned array never moves, and shrinks");
        SArray_ReleaseOwned(&owned);
    }

    void SparseSets()
    {
        SSparseSet<u64> set = SSparseSet_Make<u64>(16, "test set");
        u64* first = SSparseSet_GetOrCreate(&set, 1);
        *first = 100;
        for (u64 id = 2; id <= 5000; id++) *SSparseSet_GetOrCreate(&set, id) = id * 100;
        Expect(SSparseSet_Find(&set, 1) == first && *first == 100, "an owned set's values don't move as it grows");

        SSparseSet_Prune(&set, [](u64 id, u64&) { return id % 3 == 0; });
        bool found = SSparseSet_Count(&set) == 5000 - 1666;
        for (u64 id = 1; id <= 5000; id++)
        {
            const u64* value = SSparseSet_Find(&set, id);
            found = found && (id % 3 == 0 ? value == nullptr : value && *value == id * 100);
        }
        Expect(found, "pruning leaves every other value findable");

        SSparseSet_Prune(&set, [](u64 id, u64&) { return id > 100; });
        found = SSparseSet_Count(&set) == 67;
        for (u64 id = 1; id <= 5000; id++)
        {
            const u64* value = SSparseSet_Find(&set, id);
            found = found && (id % 3 == 0 || id > 100 ? value == nullptr : value && *value == id * 100);
        }
        Expect(found, "pruning most of a set leaves the rest findable");
        *SSparseSet_GetOrCreate(&set, 9999) = 7;
        Expect(SSparseSet_Find(&set, 9999) && *SSparseSet_Find(&set, 9999) == 7 && SSparseSet_Count(&set) == 68,
            "a pruned slot is reused");
        SSparseSet_Clear(&set);
        Expect(SSparseSet_Count(&set) == 0 && !SSparseSet_Find(&set, 1) && !SSparseSet_Find(&set, 9999), "a cleared set holds nothing");
        *SSparseSet_GetOrCreate(&set, 5) = 50;
        Expect(SSparseSet_Count(&set) == 1 && *SSparseSet_Find(&set, 5) == 50, "and fills again");
        SSparseSet_Release(&set);
    }

    void IdTables()
    {
        UI::IdTable table = { .Name = "test ids" };
        Expect(UI::IdTableGet(&table, 5) == 0 && !UI::IdTableRemove(&table, 5), "an empty table holds nothing");
        for (u64 id = 1; id <= 3000; id++) UI::IdTableSet(&table, id * 7919, (u8)(id % 200 + 1));
        for (u64 id = 1; id <= 3000; id += 2) UI::IdTableRemove(&table, id * 7919);
        bool found = table.Count == 1500;
        for (u64 id = 1; id <= 3000; id++)
        {
            const u8 value = UI::IdTableGet(&table, id * 7919);
            found = found && (id % 2 ? value == 0 : value == (u8)(id % 200 + 1));
        }
        Expect(found, "removals keep every other id findable");
        UI::IdTableRelease(&table);
        Expect(table.Count == 0 && UI::IdTableGet(&table, 2 * 7919) == 0, "a released table is empty");
        UI::IdTableSet(&table, 42, 1);
        Expect(UI::IdTableGet(&table, 42) == 1 && !strcmp(table.Name, "test ids"), "and can be used again");
        UI::IdTableRelease(&table);

        const SArenaTemp scratch = SArena_BeginScratch();
        const size_t before = scratch.Arena->Used;
        UI::IdTable borrowed = UI::IdTableIn(scratch.Arena);
        for (u64 id = 1; id <= 3000; id++) UI::IdTableSet(&borrowed, id * 7919, 1);
        found = borrowed.Count == 3000 && borrowed.Capacity >= 4000 && scratch.Arena->Used > before;
        for (u64 id = 1; id <= 3000; id++) found = found && UI::IdTableGet(&borrowed, id * 7919) == 1;
        Expect(found && UI::IdTableGet(&borrowed, 7) == 0, "a table in the caller's arena grows there");
        SArena_EndScratch(scratch);
    }

    bool Filled(const void* data, size_t bytes, u8 value)
    {
        for (size_t i = 0; i < bytes; i++)
            if (((const u8*)data)[i] != value) return false;
        return true;
    }

    void ArenaCreate()
    {
        const u32 live = SArena_LiveCount();
        SArena* a = SArena_Create({ .Name = "test", .Reserve = 1 });
        Expect(SArena_LiveCount() == live + 1, "a created arena is live");
        Expect((u8*)a < (u8*)a->Base && a->Reserved == 64 * 1024, "its header leads its reservation, which rounds up to 64 KB");

        void* empty = SArena_AllocRaw(a, 0, 64);
        Expect(((uintptr_t)empty & 63) == 0 && a->Used == 0, "zero bytes is an aligned pointer and uses nothing");
        SArena_AllocRaw(a, 1, 1);
        void* page = SArena_AllocRaw(a, 8, 4096);
        Expect(((uintptr_t)page & 4095) == 0, "alignment applies to the address");

        const SArenaTemp temp = SArena_BeginTemp(a);
        u8* bytes = SArena_PushArrayRaw<u8>(a, 100);
#if defined(_DEBUG)
        Expect(Filled(bytes, 100, 0xCD), "debug builds poison raw allocations");
#endif
        memset(bytes, 0xFF, 100);
        SArena_EndTemp(temp);
        Expect(a->Used == temp.Used && SArena_Peak(a) >= temp.Used + 100, "EndTemp frees back to BeginTemp and keeps the peak");
#if defined(_DEBUG)
        Expect(Filled(bytes, 100, 0xCD), "debug builds fill what EndTemp frees");
#endif
        u32* zeroed = SArena_PushArray<u32>(a, 25);
        Expect(Filled(zeroed, 100, 0), "PushArray zeroes reused memory");
        const u32 source[3] = { 7, 8, 9 };
        u32* copy = SArena_PushCopy(a, source, 3);
        Expect(copy[0] == 7 && copy[2] == 9, "PushCopy copies");

        const SArenaTemp nested = SArena_BeginTemp(a);
        SArena_PushArray<u8>(a, 500);
        SArena_EndTemp(nested);
        Expect(a->Used == (size_t)((u8*)(copy + 3) - (u8*)a->Base), "EndTemp restores the previous offset");

        bool counted = false;
        SArena_ForEachLive(
            [](const SArenaStats& stats, void* user)
            {
                if (stats.Name && !strcmp(stats.Name, "test")) *(bool*)user = stats.Used > 0 && stats.Committed >= stats.Used;
            },
            &counted);
        Expect(counted, "ForEachLive reports a created arena's use");

        SArena_Release(a);
        Expect(SArena_LiveCount() == live, "a released arena isn't live");
    }

    static_assert(!std::is_copy_constructible_v<SArena> && !std::is_copy_assignable_v<SArena>, "SArena is non-copyable");
    static_assert(!std::is_move_constructible_v<SArena> && !std::is_move_assignable_v<SArena>, "SArena is non-movable");

    void ArenaPushAndPoison()
    {
        struct WithDefaults
        {
            u32 Magic = 0x12345678u;
            u32 Uninit;
            u8 Tail = 42;
        };
        struct HugeState
        {
            u8 Buffer[2 << 20];
            u32 Sentinel = 0xCAFEBABEu;
        };

        SArena* a = SArena_Create({ .Name = "push" });
        const SArenaTemp temp = SArena_BeginTemp(a);
        u8* dirty = SArena_PushArrayRaw<u8>(a, sizeof(WithDefaults) * 4);
        memset(dirty, 0xAA, sizeof(WithDefaults) * 4);
        SArena_EndTemp(temp);

        WithDefaults* item = SArena_Push<WithDefaults>(a);
        Expect(item->Magic == 0x12345678u && item->Uninit == 0 && item->Tail == 42,
            "Push zeroes backing bytes and runs default member initializers");

        WithDefaults* arr = SArena_PushArray<WithDefaults>(a, 3);
        Expect(arr[0].Magic == 0x12345678u && arr[0].Uninit == 0 && arr[2].Tail == 42,
            "PushArray zeroes backing bytes and runs default member initializers on every element");

        // Allocating a 2 MB struct directly in-place must not materialize a stack temporary.
        HugeState* huge = SArena_Push<HugeState>(a);
        Expect(huge->Buffer[0] == 0 && huge->Buffer[(2 << 20) - 1] == 0 && huge->Sentinel == 0xCAFEBABEu,
            "Push constructs multi-megabyte structs in-place with zero stack temporary");
        SArena_Release(a);

        SArena* unpoisoned = SArena_Create({ .Name = "nopoison", .Flags = SArenaFlag::NoPoison });
        u8* raw = SArena_PushArrayRaw<u8>(unpoisoned, 64);
        Expect(Filled(raw, 64, 0), "NoPoison leaves fresh virtual pages untouched");
        SArena_Release(unpoisoned);
    }

    void ArenaExtendAndWrite()
    {
        SArena* a = SArena_Create({ .Name = "extend", .Reserve = 256 * 1024 });
        u8* first = SArena_PushArray<u8>(a, 16);
        u8* top = SArena_PushArray<u8>(a, 16);
        Expect(SArena_Extend(a, top, 16, 100 * 1024) && a->Used == (size_t)(top - (u8*)a->Base) + 100 * 1024 && a->Committed >= a->Used,
            "the most recent allocation grows in place, committing as it goes");
        Expect(!SArena_Extend(a, first, 16, 32), "an earlier allocation doesn't");
        Expect(!SArena_Extend(a, top, 100 * 1024, 300 * 1024), "nor past the reservation");
        Expect(SArena_Extend(a, top, 100 * 1024, 8) && a->Used == (size_t)(top - (u8*)a->Base) + 8, "it shrinks too");

        const size_t before = a->Used;
        const SArenaTail tail = SArena_BeginWrite(a, 70 * 1024);
        Expect(tail.Data == (u8*)a->Base + before && tail.Available >= 70 * 1024, "BeginWrite commits room at the end");
        memset(tail.Data, 1, 10);
        SArena_EndWrite(a, 10);
        Expect(a->Used == before + 10, "EndWrite uses what was written");
        SArena_Release(a);
    }

    void ArenaTrim()
    {
        SArena* keep = SArena_Create({ .Name = "keep" });
        SArena_PushArrayRaw<u8>(keep, 1 << 20);
        SArena_Reset(keep);
        Expect(keep->Used == 0 && keep->Committed >= (1 << 20), "Keep holds its pages over a reset");
        SArena_Trim(keep, 0);
        Expect(keep->Committed < 64 * 1024, "Trim gives back every page above the header page");
        SArena_Release(keep);

        SArena* decommit = SArena_Create({ .Name = "decommit", .Trim = SArenaTrim::Decommit });
        SArena_PushArrayRaw<u8>(decommit, 1 << 20);
        SArena_Reset(decommit);
        Expect(decommit->Committed < 64 * 1024, "Decommit gives back every page above the header page on reset");
        SArena_Release(decommit);

        SArena* adaptive = SArena_Create({ .Name = "adaptive", .Trim = SArenaTrim::Adaptive, .RetainFloor = 64 * 1024, .TrimMinimum = 64 * 1024 });
        SArena_PushArrayRaw<u8>(adaptive, 8 << 20);
        SArena_Reset(adaptive);
        Expect(adaptive->Committed >= (8 << 20), "Adaptive keeps a recent peak");
        for (u32 frame = 0; frame < SArena_AdaptiveHistoryFrames; frame++)
        {
            SArena_PushArrayRaw<u8>(adaptive, 1024);
            SArena_Reset(adaptive);
        }
        Expect(adaptive->Committed < (1 << 20), "and trims once the peak has passed");
        SArena_Release(adaptive);
    }

    void ArenaScratch()
    {
        const u32 live = SArena_LiveCount();
        const SArenaTemp outer = SArena_BeginScratch();
        const SArenaTemp inner = SArena_BeginScratch(outer.Arena);
        Expect(outer.Arena != inner.Arena, "scratch avoids the arena it is given");
        Expect(SArena_LiveCount() == live, "a thread's scratch isn't counted as live");
        SArena_PushArray<u8>(inner.Arena, 64);
        Expect(inner.Arena->Used >= 64, "scratch allocates");
        SArena_EndScratch(inner);
        Expect(inner.Arena->Used == 0, "EndScratch releases scratch allocations");
        SArena_EndScratch(outer);
    }

    void Pools()
    {
        struct Item
        {
            u64 A;
            u64 B;
            u32 C;
        };
        SPool* pool = SPool_Create<Item>("items");
        Item* first = (Item*)SPool_Alloc(pool);
        Expect(first->A == 0 && first->C == 0 && SPool_Live(pool) == 1 && SPool_Committed(pool) > 0, "a slot is zeroed and commits a page");
        first->A = 5;
        SPool_Free(pool, first);
        Item* kept = (Item*)SPool_Alloc(pool);
        Expect(kept == first && kept->A == 0, "a freed slot is reused, zeroed");

        constexpr u32 c_count = 20000;
        Item** items = SArena_PushArrayRaw<Item*>(g_arena, c_count);
        for (u32 i = 0; i < c_count; i++)
        {
            items[i] = (Item*)SPool_Alloc(pool);
            items[i]->C = i;
        }
        bool intact = SPool_Live(pool) == c_count + 1;
        for (u32 i = 0; i < c_count; i++) intact = intact && items[i]->C == i;
        Expect(intact, "slots spread over slabs keep their contents");

        const size_t full = SPool_Committed(pool);
        for (u32 i = 0; i < c_count; i++) SPool_Free(pool, items[i]);
        Expect(full > 4 * 64 * 1024 && SPool_Committed(pool) <= 2 * 64 * 1024 && SPool_Live(pool) == 1,
            "empty slabs give their pages back, all but one");
        Item* refilled = (Item*)SPool_Alloc(pool);
        Expect(refilled && refilled->C == 0, "a slab that gave its pages back is used again");
        SPool_Release(pool);
    }

#if !defined(_DEBUG)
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

    void Colors()
    {
        static_assert(Color(0x336699) == Color(0x33, 0x66, 0x99, 0xFF), "Color(0xRRGGBB) is opaque RGB");
        static_assert(Color::Rgb(0x336699) == Color(0x33, 0x66, 0x99, 0xFF), "Color::Rgb reads RRGGBB");
        static_assert(Color::Rgba(0xFF000080) == Color(0xFF, 0x00, 0x00, 0x80), "Color::Rgba reads RRGGBBAA, alpha last");
        static_assert(Color::Rgba(0x00FF00FF) == Color(0x00, 0xFF, 0x00, 0xFF), "Color::Rgba keeps a leading zero red");

        const Color black = Color(0, 0, 0, 255);
        const Color white = Color(255, 255, 255, 255);
        Expect(UI::Theme::TextOn(Color(0xf97316)) == black, "TextOn orange picks black");
        Expect(UI::Theme::TextOn(Color(0x22c55e)) == black, "TextOn green picks black");
        Expect(UI::Theme::TextOn(Color(0x60a5fa)) == black, "TextOn sky picks black");
        Expect(UI::Theme::TextOn(Color(0x2563eb)) == white, "TextOn blue picks white");
        Expect(UI::Theme::TextOn(Color(0xdc2626)) == white, "TextOn red picks white");

        const UI::Theme::Definition dark = UI::Theme::GetBuiltInDark();
        auto over = [](Color bg, Color fg) {
            const f32 a = fg.A / 255.0f;
            return Color((u8)(bg.R * (1.0f - a) + fg.R * a + 0.5f), (u8)(bg.G * (1.0f - a) + fg.G * a + 0.5f),
                (u8)(bg.B * (1.0f - a) + fg.B * a + 0.5f), 255);
        };
        auto luma = [](Color c) { return (u32)c.R + (u32)c.G + (u32)c.B; };
        const Color darkControl = dark.Colors[(u8)UI::Theme::ColorToken::SurfaceControl];
        const Color darkSubtle = dark.Colors[(u8)UI::Theme::ColorToken::SurfaceSubtle];
        const Color darkBackdrops[] = {
            dark.Colors[(u8)UI::Theme::ColorToken::Background],
            dark.Colors[(u8)UI::Theme::ColorToken::Surface],
            dark.Colors[(u8)UI::Theme::ColorToken::SurfaceRaised],
            over(dark.Colors[(u8)UI::Theme::ColorToken::Surface], darkSubtle),
            over(dark.Colors[(u8)UI::Theme::ColorToken::SurfaceRaised], darkSubtle),
        };
        for (Color bg : darkBackdrops)
        {
            Expect(luma(over(bg, darkControl)) > luma(bg), "Dark SurfaceControl composites lighter over every dark surface");
        }

        bool exact = true;
        for (u32 r = 0; r < 256; r += 15)
            for (u32 g = 0; g < 256; g += 15)
                for (u32 b = 0; b < 256; b += 15)
                {
                    const Color color((u8)r, (u8)g, (u8)b, 200);
                    exact &= UI::ColorPicker::HsvToRgb(UI::ColorPicker::RgbToHsv(color), 200) == color;
                }
        Expect(exact, "RGB <-> HSV round-trips");
        const UI::ColorPicker::Hsv blue = UI::ColorPicker::RgbToHsv(Color(0, 0, 255));
        Expect(blue.H > 239.9f && blue.H < 240.1f && blue.S == 1.0f && blue.V == 1.0f, "blue HSV");
        Expect(UI::ColorPicker::RgbToHsv(Color(128, 128, 128)).S == 0.0f, "gray has zero saturation");
        Expect(UI::ColorPicker::HsvToRgb({ 120.0f, 1.0f, 1.0f }) == Color(0, 255, 0), "120 deg is green");
        Expect(UI::ColorPicker::HsvToRgb({ 360.0f, 1.0f, 1.0f }) == Color(255, 0, 0), "360 deg wraps to red");
        Expect(UI::ColorPicker::HsvToRgb({ -60.0f, 1.0f, 1.0f }) == Color(255, 0, 255), "-60 deg wraps to magenta");

        Color parsed = {};
        Expect(UI::ColorPicker::ParseColorHex(S(" #1A2b3C "), 9, &parsed) && parsed == Color(0x1A, 0x2B, 0x3C, 255), "ParseColorHex trims and parses #RRGGBB");
        Expect(UI::ColorPicker::ParseColorHex(S("f0a8"), 4, &parsed) && parsed == Color(0xFF, 0x00, 0xAA, 0x88), "ParseColorHex parses RGBA shorthand");
        Expect(!UI::ColorPicker::ParseColorHex(S("#12345"), 6, &parsed) && !UI::ColorPicker::ParseColorHex(S("#12345g"), 7, &parsed), "ParseColorHex rejects invalid hex");
        SChar text[16];
        UI::ColorPicker::FormatColorHex(Color(0x1A, 0x2B, 0x3C, 0x80), true, text, 16);
        Expect(SStr_Compare(text, S("#1A2B3C80")) == 0, "FormatColorHex formats #RRGGBBAA");
    }

    void DateMaths()
    {
        Expect(UI::Calendar::IsLeapYear(2000) && UI::Calendar::IsLeapYear(2024) && UI::Calendar::IsLeapYear(1600), "leap years");
        Expect(!UI::Calendar::IsLeapYear(1900) && !UI::Calendar::IsLeapYear(2023) && !UI::Calendar::IsLeapYear(2100), "non-leap years");
        Expect(UI::Calendar::DaysInMonth(2024, 2) == 29 && UI::Calendar::DaysInMonth(2023, 2) == 28 && UI::Calendar::DaysInMonth(2024, 4) == 30, "days in month");
        Expect(UI::Calendar::DaysInMonth(2024, 12) == 31 && UI::Calendar::DaysInMonth(2024, 13) == 0, "December and out-of-range month");
        Expect(UI::Calendar::IsValid({ 2024, 2, 29 }) && !UI::Calendar::IsValid({ 2023, 2, 29 }) && !UI::Calendar::IsValid({ 2024, 0, 1 }), "date validity");
        Expect(UI::Calendar::DayOfWeek({ 2024, 5, 17 }) == UI::Calendar::Weekday::Friday, "2024-05-17 is Friday");
        Expect(UI::Calendar::DayOfWeek({ 2000, 1, 1 }) == UI::Calendar::Weekday::Saturday, "2000-01-01 is Saturday");
        Expect(UI::Calendar::DayOfWeek({ 1970, 1, 1 }) == UI::Calendar::Weekday::Thursday, "1970-01-01 is Thursday");
        Expect(UI::Calendar::DayOfWeek({ 1582, 10, 15 }) == UI::Calendar::Weekday::Friday, "1582-10-15 is Friday");
        Expect((UI::Calendar::AddMonths({ 2024, 1, 31 }, 1) == UI::Calendar::Date{ 2024, 2, 29 }), "AddMonths clamps to leap Feb");
        Expect((UI::Calendar::AddMonths({ 2023, 1, 31 }, 1) == UI::Calendar::Date{ 2023, 2, 28 }), "AddMonths clamps to common Feb");
        Expect((UI::Calendar::AddMonths({ 2024, 11, 30 }, 3) == UI::Calendar::Date{ 2025, 2, 28 }), "AddMonths crosses year");
        Expect((UI::Calendar::AddMonths({ 2024, 3, 15 }, -14) == UI::Calendar::Date{ 2023, 1, 15 }), "AddMonths negative");
        Expect((UI::Calendar::AddDays({ 2023, 12, 31 }, 1) == UI::Calendar::Date{ 2024, 1, 1 }), "AddDays next year");
        Expect((UI::Calendar::AddDays({ 2024, 3, 1 }, -1) == UI::Calendar::Date{ 2024, 2, 29 }), "AddDays leap day back");
        Expect((UI::Calendar::AddDays({ 2024, 1, 1 }, 366) == UI::Calendar::Date{ 2025, 1, 1 }), "AddDays leap year");
        Expect(UI::Calendar::Compare({ 2024, 5, 17 }, { 2024, 6, 1 }) < 0 && UI::Calendar::Compare({ 2024, 5, 17 }, { 2024, 5, 17 }) == 0, "date compare");

        SChar text[32];
        UI::Calendar::FormatDateIso({ 2024, 5, 7 }, text, 32);
        Expect(SStr_Compare(text, S("2024-05-07")) == 0, "FormatDateIso");
        UI::Calendar::FormatDateLong({ 2024, 5, 7 }, text, 32);
        Expect(SStr_Compare(text, S("May 7, 2024")) == 0, "FormatDateLong");
        UI::Calendar::Date parsed = {};
        Expect((UI::Calendar::ParseDateIso(S("2024-02-29"), 10, &parsed) && parsed == UI::Calendar::Date{ 2024, 2, 29 }), "ParseDateIso leap day");
        Expect(!UI::Calendar::ParseDateIso(S("2023-02-29"), 10, &parsed) && !UI::Calendar::ParseDateIso(S("2024-5-17"), 9, &parsed), "ParseDateIso rejects invalid");
    }

    void ImageDiscardPixels()
    {
        Image::Initialize(g_arena);
        const byte pixel[4] = { 10, 20, 30, 255 };
        Image::Internal::PixelView view = {};
        Image::Error error = Image::Error::None;

        Image::Handle kept = Image::LoadFromPixels(1, 1, 4, pixel, Image::PixelFormat::BGRA8Premultiplied).Image;
        Image::Internal::AcquirePixels(kept, &view, nullptr, nullptr);
        Image::Internal::ReleasePixels(kept, true);
        Expect(Image::Internal::AcquirePixels(kept, &view, nullptr, nullptr), "kept pixels can be uploaded again");
        Image::Internal::ReleasePixels(kept, true);

        Image::LoadOptions options = {};
        options.DiscardPixels = true;
        Image::Handle discarded = Image::LoadFromPixels(1, 1, 4, pixel, Image::PixelFormat::BGRA8Premultiplied, options).Image;
        Image::Internal::AcquirePixels(discarded, &view, nullptr, nullptr);
        Image::Internal::ReleasePixels(discarded, false);
        Expect(Image::Internal::AcquirePixels(discarded, &view, nullptr, nullptr), "failed upload keeps pixels");
        Image::Internal::ReleasePixels(discarded, true);
        Expect(Image::GetStatus(discarded) == Image::Status::Ready, "an uploaded image with discarded pixels is ready");

        const u32 lost = Image::LostCount();
        Expect(!Image::Internal::AcquirePixels(discarded, &view, &error, nullptr) && error == Image::Error::PixelsDiscarded,
            "discarded pixels can't be uploaded again");
        Image::Internal::AcquirePixels(discarded, &view, nullptr, nullptr);
        Expect(Image::GetStatus(discarded) == Image::Status::Lost && Image::LostCount() == lost + 1, "the image turns Lost, counted once");

        Image::Release(&kept);
        Image::Release(&discarded);
    }

    Size32 MeasureTwoBillion(UI::LayoutNode*, UI::Constraints) { return { 2147483648u, 20u }; }

    void LayoutHardening()
    {
        // LayoutScroll::Jump sanitizes NaN, infinities, and out-of-range floats.
        UI::LayoutScroll scroll = {};
        const f32 nan = strtof("NAN", nullptr);
        const f32 inf = strtof("INF", nullptr);
        scroll.Jump(0, nan);
        Expect(scroll.PositionX == 0.0f && scroll.TargetX == 0.0f && scroll.Transform.TranslateX == 0, "scroll jump maps NaN to 0");
        scroll.Jump(1, inf);
        Expect(scroll.PositionY == 0.0f && scroll.TargetY == 0.0f && scroll.Transform.TranslateY == 0, "scroll jump maps +Inf to 0");
        scroll.Jump(1, -inf);
        Expect(scroll.PositionY == 0.0f && scroll.TargetY == 0.0f && scroll.Transform.TranslateY == 0, "scroll jump maps -Inf to 0");
        scroll.Jump(0, 1e20f);
        Expect(isfinite(scroll.PositionX) && scroll.Transform.TranslateX > 0, "scroll jump clamps huge positive float");
        scroll.Jump(1, -1e20f);
        Expect(isfinite(scroll.PositionY) && scroll.Transform.TranslateY == INT32_MIN, "scroll jump clamps huge negative float");

        // Two 2^31-wide flex children sum to 2^32 (wraps to 0 in u32) and must still shrink to fit 1000 px.
        UI::LayoutNode root = {};
        UI::LayoutNode first = {};
        UI::LayoutNode second = {};
        root.Layout.Direction = UI::FlexDirection::Row;
        root.Layout.Width = UI::SizePixels(1000);
        root.Layout.Height = UI::SizePixels(100);
        root.Hierarchy.First = &first;
        root.Hierarchy.Last = &second;
        root.Hierarchy.ChildCount = 2;

        first.Layout.Width = UI::SizeFit();
        first.Layout.Height = UI::SizePixels(20);
        first.Layout.FlexShrink = 1;
        first.Layout.Overflow = UI::Overflow::Hidden;
        first.Measure = MeasureTwoBillion;
        first.Hierarchy.Parent = &root;
        first.Hierarchy.Next = &second;

        second.Layout.Width = UI::SizeFit();
        second.Layout.Height = UI::SizePixels(20);
        second.Layout.FlexShrink = 1;
        second.Layout.Overflow = UI::Overflow::Hidden;
        second.Measure = MeasureTwoBillion;
        second.Hierarchy.Parent = &root;
        second.Hierarchy.Prev = &first;

        const SArenaTemp scratch = SArena_BeginScratch();
        UI::Constraints constraints = { 1000, 1000, 100, 100, 1000, 100 };
        UI::LayoutMeasure(&root, constraints, scratch.Arena);
        SArena_EndScratch(scratch);
        Expect(first.Geometry.DesiredSize.Width == 500 && second.Geometry.DesiredSize.Width == 500,
            "flex shrink does not wrap u32 child-size totals");
    }

    void FlyoutPlacementClamping()
    {
        UI::Overlay::FlyoutParams params = {};
        params.AnchorRect = { 70000, 70000, 70100, 70030 };
        params.Anchor = UI::Overlay::Anchor::Bottom;
        params.MinWidth = 100;
        const UI::Overlay::Placement below =
            UI::Overlay::ResolvePlacement(params, { 200, 150 }, { 80000, 80000 });
        Expect(below.MaxWidth == UINT16_MAX && below.MaxHeight <= UINT16_MAX, "flyout sizes clamp to u16 on oversized windows");
        Expect(below.PanelOffset.Left >= 0 && below.PanelOffset.Left <= INT16_MAX, "flyout left offset clamps to non-negative i16");
        Expect((below.PanelOffset.Top == UI::InsetAuto || below.PanelOffset.Top >= 0)
                && (below.PanelOffset.Bottom == UI::InsetAuto || below.PanelOffset.Bottom >= 0),
            "flyout vertical offset does not wrap negative");

        params.Anchor = UI::Overlay::Anchor::Right;
        const UI::Overlay::Placement beside =
            UI::Overlay::ResolvePlacement(params, { 200, 150 }, { 80000, 80000 });
        Expect(beside.MaxHeight == UINT16_MAX && beside.PanelOffset.Top >= 0 && beside.PanelOffset.Left >= 0,
            "beside-anchor flyout clamps size and inset offsets on oversized windows");
    }

    void PathStrokeAA()
    {
        auto tessellate = [](Renderer::PathView view, const Renderer::PathStyle& style, SArray<Renderer::PathInternal::MeshVertex>* verts,
                              SArray<u32>* indices, bool allowPixelSnapping = true) -> bool
        {
            *verts = SArray_Make<Renderer::PathInternal::MeshVertex>(g_arena, 64);
            *indices = SArray_Make<u32>(g_arena, 128);
            Renderer::PathInternal::MeshWriter writer(verts, indices);
            return Renderer::PathInternal::Tessellate(
                g_arena, view, style, Matrix3x2{}, 1.0f, 1.0f, { 0, 0, 200, 200 }, &writer, allowPixelSnapping);
        };

        // Unsnapped 1.5 px horizontal stroke: core inset by 0.5 px (20 +/- 0.25) + 1 px fringe (20 +/- 1.25).
        Renderer::PathBuilder horiz(g_arena, 4);
        horiz.MoveTo(10.0f, 20.0f).LineTo(90.0f, 20.0f);
        SArray<Renderer::PathInternal::MeshVertex> verts = {};
        SArray<u32> indices = {};
        Expect(tessellate(horiz.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 1.5f), &verts, &indices),
            "unsnapped 1.5 px stroke tessellates");
        f32 minY = 1e9f, maxY = -1e9f;
        f32 coreMinY = 1e9f, coreMaxY = -1e9f;
        for (u32 i = 0; i < verts.Count; ++i)
        {
            minY = verts.Data[i].Y < minY ? verts.Data[i].Y : minY;
            maxY = verts.Data[i].Y > maxY ? verts.Data[i].Y : maxY;
            if ((verts.Data[i].Color & 0xFFu) == 255u)
            {
                coreMinY = verts.Data[i].Y < coreMinY ? verts.Data[i].Y : coreMinY;
                coreMaxY = verts.Data[i].Y > coreMaxY ? verts.Data[i].Y : coreMaxY;
            }
        }
        Expect(fabsf(coreMinY - 19.75f) < 0.01f && fabsf(coreMaxY - 20.25f) < 0.01f,
            "unsnapped 1.5 px stroke insets opaque core by 0.5 px per side");
        Expect(fabsf(minY - 18.75f) < 0.01f && fabsf(maxY - 21.25f) < 0.01f,
            "unsnapped 1.5 px stroke outer AA fringe spans nominal width + 1 px");

        // Unsnapped 1.0 px and 0.5 px strokes stay valid on a 2-point diagonal and scale alpha below 1 px.
        Renderer::PathBuilder diag(g_arena, 4);
        diag.MoveTo(10.0f, 10.0f).LineTo(90.0f, 40.0f);
        Expect(tessellate(diag.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 1.0f), &verts, &indices) && verts.Count > 0,
            "unsnapped 1.0 px diagonal stroke does not collapse");
        u32 maxAlpha1 = 0;
        for (u32 i = 0; i < verts.Count; ++i)
            if ((verts.Data[i].Color & 0xFFu) > maxAlpha1) maxAlpha1 = verts.Data[i].Color & 0xFFu;
        Expect(maxAlpha1 == 255u, "1.0 px stroke keeps full peak alpha");

        Expect(tessellate(diag.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 0.5f), &verts, &indices) && verts.Count > 0,
            "unsnapped 0.5 px hairline stroke tessellates");
        u32 maxAlphaHalf = 0;
        for (u32 i = 0; i < verts.Count; ++i)
            if ((verts.Data[i].Color & 0xFFu) > maxAlphaHalf) maxAlphaHalf = verts.Data[i].Color & 0xFFu;
        Expect(maxAlphaHalf >= 125u && maxAlphaHalf <= 130u, "0.5 px hairline scales peak alpha to ~50%");

        // Snapped horizontal 1.0 px stroke keeps exact 1 px height with no vertical AA blur.
        Expect(tessellate(horiz.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 1.0f).AlignStrokeToPixelGrid(), &verts, &indices),
            "snapped 1.0 px horizontal stroke tessellates");
        minY = 1e9f;
        maxY = -1e9f;
        for (u32 i = 0; i < verts.Count; ++i)
        {
            minY = verts.Data[i].Y < minY ? verts.Data[i].Y : minY;
            maxY = verts.Data[i].Y > maxY ? verts.Data[i].Y : maxY;
        }
        Expect(fabsf((maxY - minY) - 1.0f) < 0.01f, "snapped 1.0 px horizontal stroke stays 1 px crisp");

        // Disabling pixel snapping via allowPixelSnapping=false suppresses AlignStrokeToPixelGrid.
        Expect(tessellate(horiz.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 1.0f).AlignStrokeToPixelGrid(), &verts,
                   &indices, false),
            "1.0 px horizontal stroke with allowPixelSnapping=false tessellates");
        minY = 1e9f;
        maxY = -1e9f;
        for (u32 i = 0; i < verts.Count; ++i)
        {
            minY = verts.Data[i].Y < minY ? verts.Data[i].Y : minY;
            maxY = verts.Data[i].Y > maxY ? verts.Data[i].Y : maxY;
        }
        Expect(fabsf((maxY - minY) - 2.01f) < 0.01f, "allowPixelSnapping=false keeps unsnapped AA fringe even with AlignStrokeToPixelGrid");
    }

    void PathOscillatingTessellation()
    {
        auto tessellate = [](Renderer::PathView view, const Renderer::PathStyle& style, SArray<Renderer::PathInternal::MeshVertex>* verts,
                              SArray<u32>* indices) -> bool
        {
            *verts = SArray_Make<Renderer::PathInternal::MeshVertex>(g_arena, 256);
            *indices = SArray_Make<u32>(g_arena, 512);
            Renderer::PathInternal::MeshWriter writer(verts, indices);
            return Renderer::PathInternal::Tessellate(g_arena, view, style, Matrix3x2{}, 1.0f, 1.0f, { 0, 0, 1200, 1200 }, &writer);
        };

        auto coreSignedArea = [](const SArray<Renderer::PathInternal::MeshVertex>& verts, const SArray<u32>& indices) -> f64
        {
            f64 area = 0.0;
            for (u32 i = 0; i + 2 < indices.Count; i += 3)
            {
                const auto& a = verts.Data[indices.Data[i]];
                const auto& b = verts.Data[indices.Data[i + 1]];
                const auto& c = verts.Data[indices.Data[i + 2]];
                if ((a.Color & 0xFFu) == 0 || (b.Color & 0xFFu) == 0 || (c.Color & 0xFFu) == 0) continue;
                area += 0.5 * ((f64)(b.X - a.X) * (f64)(c.Y - a.Y) - (f64)(b.Y - a.Y) * (f64)(c.X - a.X));
            }
            return area;
        };

        // Horizontal oscillating area (triggers X-sweep): linear triangle count and exact area.
        constexpr u32 c_points = 512;
        Renderer::PathBuilder horizArea(g_arena, c_points + 4);
        horizArea.MoveTo(10.0f, 310.0f);
        f64 expectedArea = 0.0;
        f32 prevX = 10.0f;
        f32 prevY = 0.0f;
        for (u32 i = 0; i < c_points; ++i)
        {
            const f32 x = 10.0f + (f32)i * 2.0f;
            const f32 y = (i & 1) ? 100.0f + (f32)(i % 37) : 220.0f - (f32)(i % 29);
            horizArea.LineTo(x, y);
            if (i > 0) expectedArea += 0.5 * ((310.0 - (f64)prevY) + (310.0 - (f64)y)) * (f64)(x - prevX);
            prevX = x;
            prevY = y;
        }
        horizArea.LineTo(prevX, 310.0f).Close();

        SArray<Renderer::PathInternal::MeshVertex> verts = {};
        SArray<u32> indices = {};
        Expect(tessellate(horizArea.View(), Renderer::PathStyle{}.Fill(Color(255, 255, 255, 255)), &verts, &indices),
            "horizontal oscillating area tessellates");
        Expect(indices.Count / 3 < c_points * 8, "horizontal oscillating area emits linear O(N) triangles");
        Expect(fabs(coreSignedArea(verts, indices) - expectedArea) < 1.0,
            "transposed X-sweep fill preserves exact positive CW winding and area");

        // Diagonal 45-degree oscillating sawtooth (dense along BOTH axes, exercises LeftEdge span matching directly).
        Renderer::PathBuilder diagSaw(g_arena, c_points + 4);
        diagSaw.MoveTo(50.0f, 50.0f);
        for (u32 i = 0; i < c_points; ++i)
        {
            const f32 s = (f32)i * 1.5f;
            const f32 offset = (i & 1) ? 40.0f + (f32)(i % 19) : -40.0f - (f32)(i % 17);
            const f32 x = 120.0f + s + offset;
            const f32 y = 120.0f + s - offset;
            diagSaw.LineTo(x, y);
        }
        diagSaw.LineTo(120.0f + (f32)c_points * 1.5f + 100.0f, 120.0f + (f32)c_points * 1.5f + 100.0f).Close();
        Expect(tessellate(diagSaw.View(), Renderer::PathStyle{}.Fill(Color(255, 255, 255, 255)), &verts, &indices),
            "diagonal oscillating sawtooth tessellates");
        Expect(indices.Count / 3 < c_points * 16, "diagonal oscillating sawtooth avoids O(N^2) span splits");

        // Sharp hairpin polyline (directionDot < -0.98f): opaque stroke bypasses fill fallback, translucent stays bounded.
        Renderer::PathBuilder spiky(g_arena, c_points + 2);
        for (u32 i = 0; i < c_points; ++i)
        {
            const f32 x = 20.0f + (f32)i * 0.5f;
            const f32 y = (i & 1) ? 40.0f + (f32)(i % 11) : 240.0f - (f32)(i % 13);
            if (i == 0) spiky.MoveTo(x, y);
            else spiky.LineTo(x, y);
        }
        Expect(tessellate(spiky.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 2.0f), &verts, &indices),
            "opaque spiky hairpin stroke tessellates");
        Expect(indices.Count / 3 < c_points * 16, "opaque hairpin stroke uses direct O(N) core path");

        Expect(tessellate(spiky.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 128), 2.0f), &verts, &indices),
            "translucent spiky hairpin stroke tessellates");
        Expect(indices.Count / 3 < c_points * 32, "translucent hairpin stroke avoids O(N^2) trapezoid blowup");
    }

    void Transform32FloatTranslation()
    {
        const Transform32 a = { 1.5f, -2.25f, 2.0f, 0.5f };
        const Transform32 b = { 0.75f, 3.5f, 1.5f, 2.0f };
        const Transform32 composed = a * b;
        Expect(a.HasTranslation() && !a.IsIdentity(), "fractional Transform32 reports translation");
        Expect(fabsf(composed.TranslateX - 3.0f) < 0.001f && fabsf(composed.TranslateY - (-0.5f)) < 0.001f,
            "Transform32 composition preserves fractional translations");
        Expect(fabsf(composed.ScaleX - 3.0f) < 0.001f && fabsf(composed.ScaleY - 1.0f) < 0.001f,
            "Transform32 composition multiplies scale");

        const Point32 pt = TransformPoint({ 10, 20 }, Transform32{ 0.6f, -0.6f });
        Expect(pt.X == 11 && pt.Y == 19, "TransformPoint rounds fractional translations");

        const Rect32 r = TransformRect({ 10, 20, 30, 40 }, Transform32{ 0.25f, -0.25f });
        Expect(r.Left == 10 && r.Top == 19 && r.Right == 31 && r.Bottom == 40,
            "TransformRect expands conservatively to cover fractional translations");

        const SArenaTemp scratch = SArena_BeginScratch();
        UI::LayoutNode root = {};
        root.Layout.Width = UI::SizePixels(100);
        root.Layout.Height = UI::SizePixels(100);
        root.Layout.Overflow = UI::Overflow::Hidden;

        UI::LayoutNode child = {};
        child.Layout.Width = UI::SizePixels(20);
        child.Layout.Height = UI::SizePixels(20);
        child.VisualTransform = { -19.5f, 0.25f, 1.0f, 1.0f };
        child.Hierarchy.Parent = &root;
        root.Hierarchy.First = root.Hierarchy.Last = &child;
        root.Hierarchy.ChildCount = 1;

        UI::LayoutMeasure(&root, { .MaxWidth = 100, .MaxHeight = 100, .TightWidth = true, .TightHeight = true }, scratch.Arena);
        UI::LayoutArrange(&root, scratch.Arena, 1.0f);
        SArena_EndScratch(scratch);
        Expect(fabsf(child.Geometry.CumulativeVisualTransform.TranslateX - (-19.5f)) < 0.001f
                   && fabsf(child.Geometry.CumulativeVisualTransform.TranslateY - 0.25f) < 0.001f,
            "LayoutArrange preserves fractional CumulativeVisualTransform");
        Expect(child.Internal.Visible, "child with 0.5px fractional overlap inside clip stays visible");
    }

    void InputTextClassificationAndQueue()
    {
        namespace Mod = Input::Modifier;
        using Input::Key;
        using Input::KeyCode;

        Expect(Input::KeyCodeCharacter(KeyCode::Space) == u' ', "Space maps to ' '");
        Expect(Input::KeyCodeCharacter(KeyCode::Numpad0) == u'0', "Numpad0 maps to '0'");
        Expect(Input::KeyCodeCharacter(KeyCode::Numpad9) == u'9', "Numpad9 maps to '9'");
        Expect(Input::KeyCodeCharacter(KeyCode::NumpadAdd) == u'+', "NumpadAdd maps to '+'");
        Expect(Input::KeyCodeCharacter(KeyCode::NumpadSubtract) == u'-', "NumpadSubtract maps to '-'");
        Expect(Input::KeyCodeCharacter(KeyCode::NumpadMultiply) == u'*', "NumpadMultiply maps to '*'");
        Expect(Input::KeyCodeCharacter(KeyCode::NumpadDivide) == u'/', "NumpadDivide maps to '/'");
        Expect(Input::KeyCodeCharacter(KeyCode::NumpadDecimal) == u'.', "NumpadDecimal maps to '.'");
        Expect(Input::KeyCodeCharacter(KeyCode::NumpadEquals) == u'=', "NumpadEquals maps to '='");
        Expect(Input::KeyCodeCharacter(KeyCode::NumpadEnter) == 0, "NumpadEnter is not a printable character");
        Expect(Input::KeyCodeCharacter(KeyCode::Escape) == 0, "Escape is not a printable character");

        Expect(Input::IsTextKey(Key::FromCode(KeyCode::Space), 0), "unmodified Space is a text key");
        Expect(Input::IsTextKey(Key::FromCode(KeyCode::Space), Mod::Shift), "Shift+Space is a text key");
        Expect(!Input::IsTextKey(Key::FromCode(KeyCode::Space), Mod::Control), "Ctrl+Space is not a text key");
        Expect(Input::IsTextKey(Key::FromCode(KeyCode::Numpad5), 0), "Numpad5 is a text key");
        Expect(Input::IsTextKey(Key::FromCode(KeyCode::NumpadEquals), Mod::Shift), "Shift+NumpadEquals is a text key");
        Expect(!Input::IsTextKey(Key::FromCode(KeyCode::Numpad5), Mod::Control), "Ctrl+Numpad5 is not a text key");
        Expect(!Input::IsTextKey(Key::FromCode(KeyCode::NumpadEnter), 0), "NumpadEnter is not a text key");

        Expect(Input::IsPrintableText(u' ', 0), "plain space is printable text");
        Expect(Input::IsPrintableText(u' ', Mod::Shift), "Shift+space is printable text");
        Expect(!Input::IsPrintableText(u' ', Mod::Control), "Ctrl+space is not printable text");
        Expect(!Input::IsPrintableText(u' ', Mod::Control | Mod::Shift), "Ctrl+Shift+space is not printable text");
        Expect(!Input::IsPrintableText(u' ', Mod::Super), "Super+space is not printable text");
        Expect(Input::IsPrintableText(u'@', Mod::Control | Mod::Alt), "AltGr (Ctrl+Alt) printable text is preserved");
        Expect(Input::IsPrintableText(u'e', Mod::Alt), "Alt/Option printable text is preserved");
        Expect(!Input::IsPrintableText(0x0D, 0) && !Input::IsPrintableText(0x7F, 0), "ASCII control chars are rejected");
        Expect(!Input::IsPrintableText(0xD800, 0), "surrogates are rejected");

        EventQueue::Queue* queue = EventQueue::Create(g_arena);
        EventQueue::PostText(queue, u' ', Mod::Control);
        EventQueue::PostText(queue, u' ', Mod::Control | Mod::Shift);
        EventQueue::PostText(queue, u' ', Mod::Super);
        EventQueue::PostText(queue, 0x1B, 0);
        EventQueue::PostText(queue, 0x7F, 0);
        EventQueue::PostText(queue, u' ', 0);
        EventQueue::PostText(queue, u'@', Mod::Control | Mod::Alt);

        EventQueue::Event evt = {};
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Text && evt.Input.CodePoint == u' ' && evt.Input.Modifiers == 0,
            "PostText keeps plain space and drops non-text control chords");
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Text && evt.Input.CodePoint == u'@'
                   && evt.Input.Modifiers == (Mod::Control | Mod::Alt),
            "PostText preserves AltGr text and its modifiers");
        Expect(!EventQueue::Pop(queue, &evt), "no extra text events queued");
        EventQueue::Destroy(queue);
    }

    void EventQueueBatchingAndKeyCorrelation()
    {
        namespace Mod = Input::Modifier;
        u32 wakes = 0;
        auto onWake = [](void* user) { ++*(u32*)user; };
        EventQueue::Queue* queue = EventQueue::Create(g_arena, onWake, &wakes);

        // Empty batch fires zero wakes.
        {
            EventQueue::BatchScope empty(queue);
        }
        Expect(wakes == 0 && EventQueue::IsEmpty(queue), "empty BatchScope triggers no wake");

        // Nested batch hides events from Pop/IsEmpty until outermost EndBatch, then wakes once.
        u32 pressId = 0;
        u32 repeatId = 0;
        {
            EventQueue::BatchScope outer(queue);
            pressId = EventQueue::PostKey(queue, Input::Keys::Character(u'a'), Input::KeyPhase::Press, Mod::Shift);
            EventQueue::PostText(queue, u'A', Mod::Shift, pressId);
            {
                EventQueue::BatchScope inner(queue);
                repeatId = EventQueue::PostKey(queue, Input::Keys::Character(u'a'), Input::KeyPhase::Repeat, Mod::Shift);
                EventQueue::PostText(queue, u'A', Mod::Shift, repeatId);
            }
            Expect(wakes == 0 && EventQueue::IsEmpty(queue), "inner EndBatch keeps events hidden and un-woken");
        }
        Expect(wakes == 1 && !EventQueue::IsEmpty(queue), "outer EndBatch commits atomically and wakes once");
        Expect(pressId != 0 && repeatId != 0 && pressId != repeatId, "Press and Repeat get distinct non-zero KeyEventIds");

        EventQueue::Event evt = {};
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Key && evt.Input.KeyEventId == pressId,
            "first popped event is Key Press with pressId");
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Text && evt.Input.CodePoint == u'A'
                   && evt.Input.Modifiers == Mod::Shift && evt.Input.KeyEventId == pressId,
            "second popped event is linked Text with matching KeyEventId and Modifiers");
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Key && evt.Input.KeyEventId == repeatId,
            "third popped event is Key Repeat with repeatId");
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Text && evt.Input.KeyEventId == repeatId,
            "fourth popped event is linked Repeat Text");
        Expect(!EventQueue::Pop(queue, &evt), "queue drained");

        // Release gets KeyEventId == 0; standalone PostText gets KeyEventId == 0.
        const u32 releaseId = EventQueue::PostKey(queue, Input::Keys::Character(u'a'), Input::KeyPhase::Release, 0);
        EventQueue::PostText(queue, u'z', 0);
        Expect(releaseId == 0, "Key Release returns KeyEventId == 0");
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Key && evt.Input.KeyEventId == 0,
            "Key Release carries KeyEventId == 0");
        Expect(EventQueue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::Text && evt.Input.CodePoint == u'z'
                   && evt.Input.KeyEventId == 0,
            "standalone Text carries KeyEventId == 0");

        // Grow() inside an open batch preserves CommittedTail for pre-batch events while keeping batch events hidden.
        wakes = 0;
        EventQueue::PostText(queue, u'0', 0);
        Expect(wakes == 1, "pre-batch event wakes");
        {
            EventQueue::BatchScope growBatch(queue);
            for (u32 i = 0; i < 300; ++i) EventQueue::PostText(queue, u'1', 0);
            Expect(wakes == 1, "growing inside batch does not wake");
            Expect(EventQueue::Pop(queue, &evt) && evt.Input.CodePoint == u'0', "pre-batch event remains poppable after Grow");
            Expect(EventQueue::IsEmpty(queue) && !EventQueue::Pop(queue, &evt), "in-batch events stay hidden after Grow");
        }
        Expect(wakes == 2, "EndBatch after Grow wakes once");
        u32 popped = 0;
        while (EventQueue::Pop(queue, &evt))
        {
            Expect(evt.Input.CodePoint == u'1', "batched events preserved intact across Grow");
            ++popped;
        }
        Expect(popped == 300, "all 300 batched events committed");
        EventQueue::Destroy(queue);
    }
}

void RunCoreTests()
{
    g_arena = SArena_Create({ .Name = "core tests" });
    Colors();
    DateMaths();
    ImageDiscardPixels();
    LayoutHardening();
    FlyoutPlacementClamping();
    PathStrokeAA();
    PathOscillatingTessellation();
    Transform32FloatTranslation();
    InputTextClassificationAndQueue();
    EventQueueBatchingAndKeyCorrelation();
    JsonNumbers();
    FloatingPointKeepsNaN();
    JsonDepth();
    JsonAsUInt();
    JsonMissingMembers();
    JsonEdges();
    Strings();
    GrowableStrings();
    Arrays();
    SparseSets();
    IdTables();
    ArenaCreate();
    ArenaPushAndPoison();
    ArenaExtendAndWrite();
    ArenaTrim();
    ArenaScratch();
    Pools();
#if !defined(_DEBUG)
    ReleaseFormatMarkers();
#endif
    SArena_Release(g_arena);
}
