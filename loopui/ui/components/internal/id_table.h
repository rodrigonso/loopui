#pragma once

#include "loopui/core/crash.h"
#include "loopui/core/types/arena.h"

#include <string.h>

namespace UI
{
    // An open-addressing table from a u64 to a nonzero byte, for the sets collections keep: selected
    // rows, expanded nodes. Its arena is created on the first insert and freed by IdTableRelease,
    // after which the table can be used again. One made by IdTableIn lives in the caller's arena.
    struct IdTable
    {
        const char* Name = "id table";
        u64* IDs = nullptr;
        u8* Values = nullptr; // 0 marks an empty slot
        u32 Capacity = 0;
        u32 Count = 0;
        SArena* Arena = nullptr;
        bool Borrowed = false; // Arena is the caller's: growth leaves old blocks to it, and nothing is released
    };

    namespace Internal
    {
        constexpr u32 c_idTableInitialCapacity = 64;

        inline u32 IdTableHome(u64 id, u32 mask)
        {
            u64 h = id ^ (id >> 32);
            h *= 0x9E3779B97F4A7C15ull;
            h ^= h >> 32;
            return (u32)h & mask;
        }

        // The slot holding the id, or the empty slot that ends its run. The table is at most three
        // quarters full, so there is one.
        inline u32 IdTableProbe(const IdTable* table, u64 id)
        {
            const u32 mask = table->Capacity - 1;
            u32 slot = IdTableHome(id, mask);
            while (table->Values[slot] && table->IDs[slot] != id) slot = (slot + 1) & mask;
            return slot;
        }

        inline void IdTableAllocate(IdTable* table, u32 capacity)
        {
            table->IDs = SArena_PushArrayRaw<u64>(table->Arena, capacity);
            table->Values = SArena_PushArray<u8>(table->Arena, capacity);
            table->Capacity = capacity;
        }

        // Doubles the table, rebuilding it from the start of its arena through scratch, or in a borrowed
        // arena after what it holds.
        inline void IdTableGrow(IdTable* table)
        {
            if (table->Borrowed)
            {
                const u64* ids = table->IDs;
                const u8* values = table->Values;
                const u32 oldCapacity = table->Capacity;
                S_FAIL_IF(oldCapacity > UINT32_MAX / 2, LOOPUI_S("An id table outgrew its capacity"));
                IdTableAllocate(table, oldCapacity ? oldCapacity * 2 : c_idTableInitialCapacity);
                for (u32 i = 0; i < oldCapacity; i++)
                {
                    if (!values[i]) continue;
                    const u32 slot = IdTableProbe(table, ids[i]);
                    table->IDs[slot] = ids[i];
                    table->Values[slot] = values[i];
                }
                return;
            }
            if (!table->Arena)
            {
                table->Arena = SArena_Create({ .Name = table->Name });
                IdTableAllocate(table, c_idTableInitialCapacity);
                return;
            }
            const u32 oldCapacity = table->Capacity;
            S_FAIL_IF(oldCapacity > UINT32_MAX / 2, LOOPUI_S("An id table outgrew its capacity"));
            const SArenaTemp scratch = SArena_BeginScratch();
            const u64* ids = SArena_PushCopy<u64>(scratch.Arena, table->IDs, oldCapacity);
            const u8* values = SArena_PushCopy<u8>(scratch.Arena, table->Values, oldCapacity);
            SArena_Reset(table->Arena);
            IdTableAllocate(table, oldCapacity * 2);
            for (u32 i = 0; i < oldCapacity; i++)
            {
                if (!values[i]) continue;
                const u32 slot = IdTableProbe(table, ids[i]);
                table->IDs[slot] = ids[i];
                table->Values[slot] = values[i];
            }
            SArena_EndScratch(scratch);
        }
    }

    // A table in an arena the caller owns, such as a scratch scope, which frees it: never released.
    inline IdTable IdTableIn(SArena* arena, const char* name = "id table")
    {
        IdTable table = {};
        table.Name = name;
        table.Arena = arena;
        table.Borrowed = true;
        return table;
    }

    inline u8 IdTableGet(const IdTable* table, u64 id)
    {
        if (!table->Capacity) return 0;
        return table->Values[Internal::IdTableProbe(table, id)];
    }

    // `value` must not be 0. True when the id was added rather than updated.
    inline bool IdTableSet(IdTable* table, u64 id, u8 value)
    {
        if (((u64)table->Count + 1) * 4 > (u64)table->Capacity * 3) Internal::IdTableGrow(table);
        const u32 slot = Internal::IdTableProbe(table, id);
        const bool added = !table->Values[slot];
        if (added)
        {
            table->IDs[slot] = id;
            table->Count++;
        }
        table->Values[slot] = value;
        return added;
    }

    // Backward-shift deletion: an entry after the hole moves into it unless its home lies
    // cyclically within (hole, next]. True when the id was there.
    inline bool IdTableRemove(IdTable* table, u64 id)
    {
        if (!table->Capacity) return false;
        u32 hole = Internal::IdTableProbe(table, id);
        if (!table->Values[hole]) return false;
        const u32 mask = table->Capacity - 1;
        for (u32 next = (hole + 1) & mask; table->Values[next]; next = (next + 1) & mask)
        {
            const u32 home = Internal::IdTableHome(table->IDs[next], mask);
            const bool between = hole <= next ? (hole < home && home <= next) : (hole < home || home <= next);
            if (between) continue;
            table->IDs[hole] = table->IDs[next];
            table->Values[hole] = table->Values[next];
            hole = next;
        }
        table->Values[hole] = 0;
        table->Count--;
        return true;
    }

    inline void IdTableClear(IdTable* table)
    {
        if (table->Values) memset(table->Values, 0, table->Capacity);
        table->Count = 0;
    }

    inline void IdTableRelease(IdTable* table)
    {
        S_FAIL_IF(table->Borrowed, LOOPUI_S("An id table made with IdTableIn is freed with its arena, not released"));
        SArena_Release(table->Arena);
        const char* name = table->Name;
        *table = {};
        table->Name = name;
    }
}
