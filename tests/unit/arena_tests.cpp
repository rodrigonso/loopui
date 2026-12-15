#include "tests/unit/support.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/types/spool.h"
#include <type_traits>

namespace UnitTests
{
    static bool Filled(const void* data, size_t bytes, u8 value)
    {
        for (size_t i = 0; i < bytes; i++)
            if (((const u8*)data)[i] != value) return false;
        return true;
    }

    void Arena_CreateAndRelease_TrackLiveReservations()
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

    void Arena_Push_InitializesObjectsAndHonorsPoisonFlags()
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

        HugeState* huge = SArena_Push<HugeState>(a);
        Expect(huge->Buffer[0] == 0 && huge->Buffer[(2 << 20) - 1] == 0 && huge->Sentinel == 0xCAFEBABEu,
            "Push constructs multi-megabyte structs in-place with zero stack temporary");
        SArena_Release(a);

        SArena* unpoisoned = SArena_Create({ .Name = "nopoison", .Flags = SArenaFlag::NoPoison });
        u8* raw = SArena_PushArrayRaw<u8>(unpoisoned, 64);
        Expect(Filled(raw, 64, 0), "NoPoison leaves fresh virtual pages untouched");
        SArena_Release(unpoisoned);
    }

    void Arena_ExtendAndEndWrite_CommitOnlyUsedBytes()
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

    void Arena_Reset_TrimsPagesAccordingToPolicy()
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

    void Arena_NestedScratch_AvoidsConflictsAndRestoresUsage()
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

    void Pool_ReleasedSlabs_ReturnPagesAndRemainReusable()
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
}
