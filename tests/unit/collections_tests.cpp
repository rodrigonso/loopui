#include "tests/unit/support.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/ui/components/internal/id_table.h"

namespace UnitTests
{
    void Array_RemovalAndGrowth_PreserveOrderAndOwnedStorage()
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

    void SparseSet_RemovalAndRefill_PreserveMembership()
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

    void IdTable_GrowthAndRelease_RespectArenaOwnership()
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
}
