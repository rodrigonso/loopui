#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/utils.h"
#include "loopui/core/compiler.h"

#include <string.h>

namespace SSparseSetInternal
{
    struct Slot
    {
        u64 ID;
        u32 Dense;
    };
}

template <typename TValue> struct SSparseSet
{
    static_assert(__is_trivially_copyable(TValue), "SSparseSet requires trivially copyable values");

    TValue* Values;
    u64* IDs;
    u8* Alive;
    u32* FreeStack;
    SSparseSetInternal::Slot* Sparse;
    SArena* Arena;       // A set made in an arena: everything is there, and growth leaves old blocks.
    SArena* ValuesArena; // An owned set's values, alone so they grow in place and never move.
    SArena* IndexArena;  // An owned set's IDs, liveness, free stack and table, rebuilt as it grows.
    u32 HighWater;
    u32 LiveCount;
    u32 FreeCount;
    u32 DenseCapacity;
    u32 SparseCapacity;
};

namespace SSparseSetInternal
{
    inline u32 NextPow2(u32 v)
    {
        v--;
        v |= v >> 1;
        v |= v >> 2;
        v |= v >> 4;
        v |= v >> 8;
        v |= v >> 16;
        return v + 1;
    }

    inline u32 HomeSlot(u64 id, u32 mask)
    {
        u64 mixed = id ^ (id >> 32);
        mixed *= 0x9E3779B97F4A7C15ull;
        mixed ^= mixed >> 32;
        return (u32)mixed & mask;
    }

    template <typename TValue> u32 FindSlot(SSparseSet<TValue>* set, u64 id)
    {
        u32 mask = set->SparseCapacity - 1;
        u32 start = HomeSlot(id, mask);
        for (u32 probe = 0; probe < set->SparseCapacity; ++probe)
        {
            u32 idx = (start + probe) & mask;
            const Slot& slot = set->Sparse[idx];
            if (slot.Dense == UINT32_MAX || slot.ID == id) return idx;
        }
        return UINT32_MAX;
    }

    template <typename TValue> void ClearSparse(SSparseSet<TValue>* set) { memset(set->Sparse, 0xFF, sizeof(Slot) * set->SparseCapacity); }

    template <typename TValue> void RebuildSparse(SSparseSet<TValue>* set)
    {
        ClearSparse(set);
        for (u32 i = 0; i < set->HighWater; ++i)
        {
            if (!set->Alive[i]) continue;
            u32 slot = FindSlot(set, set->IDs[i]);
            set->Sparse[slot] = { set->IDs[i], i };
        }
    }

    // Backward-shift deletion: an entry after the hole moves into it unless its home lies
    // cyclically within (hole, next]. The table is at most half full, so a gap ends the run.
    template <typename TValue> void RemoveFromSparse(SSparseSet<TValue>* set, u64 id)
    {
        const u32 mask = set->SparseCapacity - 1;
        u32 hole = FindSlot(set, id);
        if (hole == UINT32_MAX || set->Sparse[hole].Dense == UINT32_MAX) return;
        for (u32 next = (hole + 1) & mask; set->Sparse[next].Dense != UINT32_MAX; next = (next + 1) & mask)
        {
            const u32 home = HomeSlot(set->Sparse[next].ID, mask);
            const bool between = hole <= next ? (hole < home && home <= next) : (hole < home || home <= next);
            if (between) continue;
            set->Sparse[hole] = set->Sparse[next];
            hole = next;
        }
        set->Sparse[hole] = { UINT64_MAX, UINT32_MAX };
    }

    template <typename TValue> void AllocateIndex(SSparseSet<TValue>* set, SArena* arena)
    {
        set->IDs = SArena_PushArrayRaw<u64>(arena, set->DenseCapacity);
        set->Alive = SArena_PushArrayRaw<u8>(arena, set->DenseCapacity);
        set->FreeStack = SArena_PushArrayRaw<u32>(arena, set->DenseCapacity);
        set->Sparse = SArena_PushArrayRaw<Slot>(arena, set->SparseCapacity);
    }

    template <typename TValue> void Grow(SSparseSet<TValue>* set)
    {
        const u32 oldDenseCapacity = set->DenseCapacity;
        const u32 newDenseCapacity = oldDenseCapacity * 2;
        S_FAIL_IF(newDenseCapacity <= oldDenseCapacity);
        const u32 high = set->HighWater;
        const u32 freeCount = set->FreeCount;
        u64* ids = set->IDs;
        u8* alive = set->Alive;
        u32* freeStack = set->FreeStack;

        if (set->ValuesArena)
        {
            S_FAIL_IF(!SArena_Extend(set->ValuesArena, set->Values, sizeof(TValue) * (size_t)oldDenseCapacity,
                          sizeof(TValue) * (size_t)newDenseCapacity),
                LOOPUI_S("An owned sparse set outgrew its reservation"));
        }
        else
        {
            TValue* values = SArena_PushArrayRaw<TValue>(set->Arena, newDenseCapacity);
            memcpy(values, set->Values, sizeof(TValue) * high);
            set->Values = values;
        }

        // The index moves through scratch when it is rebuilt from the start of its own arena.
        if (set->IndexArena)
        {
            const SArenaTemp scratch = SArena_BeginScratch(set->IndexArena);
            ids = SArena_PushCopy<u64>(scratch.Arena, ids, high);
            alive = SArena_PushCopy<u8>(scratch.Arena, alive, high);
            freeStack = SArena_PushCopy<u32>(scratch.Arena, freeStack, freeCount);
            SArena_Reset(set->IndexArena);
            set->DenseCapacity = newDenseCapacity;
            set->SparseCapacity = NextPow2(newDenseCapacity * 2);
            AllocateIndex(set, set->IndexArena);
            memcpy(set->IDs, ids, sizeof(u64) * high);
            memcpy(set->Alive, alive, high);
            memcpy(set->FreeStack, freeStack, sizeof(u32) * freeCount);
            SArena_EndScratch(scratch);
        }
        else
        {
            set->DenseCapacity = newDenseCapacity;
            set->SparseCapacity = NextPow2(newDenseCapacity * 2);
            AllocateIndex(set, set->Arena);
            memcpy(set->IDs, ids, sizeof(u64) * high);
            memcpy(set->Alive, alive, high);
            memcpy(set->FreeStack, freeStack, sizeof(u32) * freeCount);
        }
        memset(set->Alive + high, 0, newDenseCapacity - high);
        RebuildSparse(set);
    }

    template <typename TValue> SSparseSet<TValue> Make(SArena* valuesArena, SArena* indexArena, u32 initialCapacity)
    {
        SSparseSet<TValue> set = {};
        if (initialCapacity < 16) initialCapacity = 16;
        set.DenseCapacity = initialCapacity;
        set.SparseCapacity = NextPow2(initialCapacity * 2);
        if (set.SparseCapacity < 1024) set.SparseCapacity = 1024;
        set.Values = SArena_PushArrayRaw<TValue>(valuesArena, set.DenseCapacity);
        AllocateIndex(&set, indexArena);
        memset(set.Alive, 0, set.DenseCapacity);
        ClearSparse(&set);
        return set;
    }
}

template <typename TValue> SSparseSet<TValue> SSparseSet_MakeInArena(SArena* arena, u32 initialCapacity = 256)
{
    SSparseSet<TValue> set = SSparseSetInternal::Make<TValue>(arena, arena, initialCapacity);
    set.Arena = arena;
    return set;
}

// A set in arenas of its own: its values never move, so pointers to them last while they live.
// Free it with SSparseSet_Release.
template <typename TValue> SSparseSet<TValue> SSparseSet_Make(u32 initialCapacity = 256, const char* name = "sparse set", size_t reserve = 0)
{
    SArena* values = SArena_Create({ .Name = name, .Reserve = reserve });
    SArena* index = SArena_Create({ .Name = name, .Reserve = reserve });
    SSparseSet<TValue> set = SSparseSetInternal::Make<TValue>(values, index, initialCapacity);
    set.ValuesArena = values;
    set.IndexArena = index;
    return set;
}

template <typename TValue> void SSparseSet_Release(SSparseSet<TValue>* set)
{
    if (!set) return;
    SArena_Release(set->ValuesArena);
    SArena_Release(set->IndexArena);
    *set = {};
}

template <typename TValue> u32 SSparseSet_Count(SSparseSet<TValue>* set) { return set->LiveCount; }

template <typename TValue> void SSparseSet_Clear(SSparseSet<TValue>* set)
{
    SSparseSetInternal::ClearSparse(set);
    memset(set->Alive, 0, sizeof(u8) * set->HighWater);
    set->HighWater = 0;
    set->LiveCount = 0;
    set->FreeCount = 0;
}

template <typename TValue> TValue* SSparseSet_GetOrCreate(SSparseSet<TValue>* set, u64 id)
{
    u32 slot = SSparseSetInternal::FindSlot(set, id);
    if (slot == UINT32_MAX) return nullptr;

    u32 dense = set->Sparse[slot].Dense;
    if (dense != UINT32_MAX)
    {
        S_PREFETCH(&set->Values[dense]);
        return &set->Values[dense];
    }

    u32 newDense;
    if (set->FreeCount > 0)
    {
        newDense = set->FreeStack[--set->FreeCount];
    }
    else
    {
        if (set->HighWater >= set->DenseCapacity) SSparseSetInternal::Grow(set);
        newDense = set->HighWater++;
        slot = SSparseSetInternal::FindSlot(set, id);
        if (slot == UINT32_MAX) return nullptr;
    }

    set->Sparse[slot] = { id, newDense };
    set->IDs[newDense] = id;
    set->Alive[newDense] = 1;
    set->Values[newDense] = {};
    set->LiveCount++;
    return &set->Values[newDense];
}

template <typename TValue> TValue* SSparseSet_Find(SSparseSet<TValue>* set, u64 id)
{
    u32 slot = SSparseSetInternal::FindSlot(set, id);
    if (slot == UINT32_MAX) return nullptr;

    u32 dense = set->Sparse[slot].Dense;
    if (dense != UINT32_MAX)
    {
        S_PREFETCH(&set->Values[dense]);
        return &set->Values[dense];
    }

    return nullptr;
}

template <typename TValue, typename Predicate> void SSparseSet_Prune(SSparseSet<TValue>* set, Predicate&& shouldRemove)
{
    const u32 firstFreed = set->FreeCount;
    for (u32 i = 0; i < set->HighWater; ++i)
    {
        if (!set->Alive[i]) continue;
        if (shouldRemove(set->IDs[i], set->Values[i]))
        {
            set->Alive[i] = 0;
            set->FreeStack[set->FreeCount++] = i;
            set->LiveCount--;
        }
    }
    // Rebuilding the table costs its size plus what is left; removing in place costs each removal.
    const u32 removed = set->FreeCount - firstFreed;
    if (removed == 0) return;
    if (removed >= set->LiveCount) SSparseSetInternal::RebuildSparse(set);
    else
        for (u32 k = firstFreed; k < set->FreeCount; k++) SSparseSetInternal::RemoveFromSparse(set, set->IDs[set->FreeStack[k]]);
}

template <typename TValue, typename Func> void SSparseSet_ForEach(SSparseSet<TValue>* set, Func&& fn)
{
    for (u32 i = 0; i < set->HighWater; ++i)
    {
        if (!set->Alive[i]) continue;
        fn(set->IDs[i], set->Values[i]);
    }
}
