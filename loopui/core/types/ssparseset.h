#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/compiler.h"

#include <string.h> // memset / memmove

namespace SSparseSetInternal
{
    // Open-addressing slot. Keeping the id beside the dense index lets a probe decide hit, miss
    // or collision from this one entry rather than chasing the dense columns.
    struct Slot
    {
        u64 ID;
        u32 Dense; // UINT32_MAX when empty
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
    SArena* Arena;
    SArena* OwnedArena;
    u32 HighWater;
    u32 LiveCount;
    u32 FreeCount;
    u32 DenseCapacity;
    u32 SparseCapacity;
    u32 InitialDenseCapacity;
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

    // The slot holding id, or the empty slot where it would go. Every occupied slot names a live
    // dense entry: removal only happens through Prune and Clear, which rebuild the table.
    template <typename TValue> u32 FindSlot(SSparseSet<TValue>* set, u64 id)
    {
        u32 mask = set->SparseCapacity - 1;
        u64 mixed = id ^ (id >> 32);
        mixed *= 0x9E3779B97F4A7C15ull;
        mixed ^= mixed >> 32;
        u32 start = (u32)mixed & mask;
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

    template <typename TValue> void Grow(SSparseSet<TValue>* set)
    {
        u32 newDenseCapacity = set->DenseCapacity * 2;
        S_FAIL_IF(newDenseCapacity <= set->DenseCapacity);
        u32 newSparseCapacity = NextPow2(newDenseCapacity * 2);

        TValue* oldValues = set->Values;
        u64* oldIDs = set->IDs;
        u8* oldAlive = set->Alive;
        u32* oldFree = set->FreeStack;
        u32 savedHigh = set->HighWater;
        u32 savedFreeCount = set->FreeCount;

        if (set->OwnedArena) SArena_Reset(set->OwnedArena);

        set->Values = (TValue*)SArena_Alloc(set->Arena, sizeof(TValue) * newDenseCapacity, alignof(TValue));
        set->IDs = (u64*)SArena_Alloc(set->Arena, sizeof(u64) * newDenseCapacity, alignof(u64));
        set->Alive = (u8*)SArena_Alloc(set->Arena, sizeof(u8) * newDenseCapacity, alignof(u8));
        set->FreeStack = (u32*)SArena_Alloc(set->Arena, sizeof(u32) * newDenseCapacity, alignof(u32));
        set->Sparse = (Slot*)SArena_Alloc(set->Arena, sizeof(Slot) * newSparseCapacity, alignof(Slot));

        // Move trailing columns first, before expanded earlier columns overwrite their sources.
        memmove(set->FreeStack, oldFree, sizeof(u32) * savedFreeCount);
        memmove(set->Alive, oldAlive, sizeof(u8) * savedHigh);
        memmove(set->IDs, oldIDs, sizeof(u64) * savedHigh);
        if (set->Values != oldValues) memmove(set->Values, oldValues, sizeof(TValue) * savedHigh);

        memset(set->Alive + savedHigh, 0, newDenseCapacity - savedHigh);

        set->DenseCapacity = newDenseCapacity;
        set->SparseCapacity = newSparseCapacity;

        RebuildSparse(set);
    }
}

// Non-owning sets append on growth; value pointers may move. The caller owns the arena lifetime.
template <typename TValue> SSparseSet<TValue> SSparseSet_MakeInArena(SArena* arena, u32 initialCapacity = 256)
{
    SSparseSet<TValue> set = {};
    if (initialCapacity < 16) initialCapacity = 16;

    set.Arena = arena;

    set.DenseCapacity = initialCapacity;
    set.InitialDenseCapacity = initialCapacity;
    set.SparseCapacity = SSparseSetInternal::NextPow2(initialCapacity * 2);
    if (set.SparseCapacity < 1024) set.SparseCapacity = 1024;

    set.Values = (TValue*)SArena_Alloc(arena, sizeof(TValue) * set.DenseCapacity, alignof(TValue));
    set.IDs = (u64*)SArena_Alloc(arena, sizeof(u64) * set.DenseCapacity, alignof(u64));
    set.Alive = (u8*)SArena_Alloc(arena, sizeof(u8) * set.DenseCapacity, alignof(u8));
    set.FreeStack = (u32*)SArena_Alloc(arena, sizeof(u32) * set.DenseCapacity, alignof(u32));
    set.Sparse = (SSparseSetInternal::Slot*)SArena_Alloc(arena, sizeof(SSparseSetInternal::Slot) * set.SparseCapacity, alignof(SSparseSetInternal::Slot));

    memset(set.Alive, 0, sizeof(u8) * set.DenseCapacity);
    SSparseSetInternal::ClearSparse(&set);

    set.HighWater = 0;
    set.LiveCount = 0;
    set.FreeCount = 0;

    return set;
}

template <typename TValue> SSparseSet<TValue> SSparseSet_Make(SArena* parentArena, u32 initialCapacity = 256)
{
    SArena* owned = SArena_PushStruct(parentArena, SArena);
    *owned = SArena_MakeSmall();
    SSparseSet<TValue> set = SSparseSet_MakeInArena<TValue>(owned, initialCapacity);
    set.OwnedArena = owned;
    return set;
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
        // Re-find slot after grow (sparse table rebuilt)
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
    bool removedAny = false;
    for (u32 i = 0; i < set->HighWater; ++i)
    {
        if (!set->Alive[i]) continue;
        if (shouldRemove(set->IDs[i], set->Values[i]))
        {
            set->Alive[i] = 0;
            set->FreeStack[set->FreeCount++] = i;
            set->LiveCount--;
            removedAny = true;
        }
    }
    if (removedAny) SSparseSetInternal::RebuildSparse(set);
}

template <typename TValue, typename Func> void SSparseSet_ForEach(SSparseSet<TValue>* set, Func&& fn)
{
    for (u32 i = 0; i < set->HighWater; ++i)
    {
        if (!set->Alive[i]) continue;
        fn(set->IDs[i], set->Values[i]);
    }
}
