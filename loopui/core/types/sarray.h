#pragma once

#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/utils.h"

#include <string.h>

// A handle: a copy kept across a growth is stale. Only SArray_MakeOwned reclaims the old block.

template <typename T> struct SArray
{
    T* Data;
    u32 Count;
    u32 Capacity;
    ::SArena* Arena;
    ::SArena* OwnedArena;
};

namespace SArrayInternal
{
    template <typename T> void Grow(SArray<T>* arr, u32 minCapacity = 0)
    {
        if (minCapacity <= arr->Capacity)
        {
            S_FAIL_IF(arr->Capacity == UINT32_MAX);
            minCapacity = arr->Capacity + 1;
        }

        u32 newCapacity = max(arr->Capacity, 1u);
        while (newCapacity < minCapacity)
        {
            if (newCapacity > UINT32_MAX / 2)
            {
                newCapacity = minCapacity;
                break;
            }
            newCapacity *= 2;
        }

        T* oldData = arr->Data;
        u32 savedCount = arr->Count;

        if (arr->OwnedArena)
        {
            SArena_Reset(arr->OwnedArena);
            T* newData = (T*)SArena_Alloc(arr->OwnedArena, sizeof(T) * newCapacity, alignof(T));
            if (savedCount > 0 && newData != oldData)
            {
                memmove(newData, oldData, sizeof(T) * savedCount);
            }
            arr->Data = newData;
        }
        else
        {
            T* newData = (T*)SArena_Alloc(arr->Arena, sizeof(T) * newCapacity, alignof(T));
            if (savedCount > 0)
            {
                memcpy(newData, oldData, sizeof(T) * savedCount);
            }
            arr->Data = newData;
        }

        arr->Capacity = newCapacity;
    }
}

template <typename T> SArray<T> SArray_Make(::SArena* arena, u32 initialCapacity = 16)
{
    SArray<T> result;
    result.Arena = arena;
    result.OwnedArena = nullptr;
    result.Capacity = initialCapacity;
    result.Count = 0;
    result.Data = (T*)SArena_Alloc(arena, sizeof(T) * initialCapacity, alignof(T));
    return result;
}

template <typename T> SArray<T> SArray_MakeOwned(::SArena* parentArena, u32 initialCapacity = 16)
{
    SArray<T> result;
    result.Arena = parentArena;
    result.OwnedArena = SArena_PushStruct(parentArena, ::SArena);
    *result.OwnedArena = SArena_MakeSmall();
    result.Capacity = initialCapacity;
    result.Count = 0;
    result.Data = (T*)SArena_Alloc(result.OwnedArena, sizeof(T) * initialCapacity, alignof(T));
    return result;
}

template <typename T> T* SArray_Push(SArray<T>* arr, const T& value)
{
    if (arr->Count >= arr->Capacity)
    {
        SArrayInternal::Grow(arr);
    }
    arr->Data[arr->Count] = value;
    return &arr->Data[arr->Count++];
}

template <typename T> T* SArray_PushEmpty(SArray<T>* arr)
{
    if (arr->Count >= arr->Capacity)
    {
        SArrayInternal::Grow(arr);
    }
    T* slot = &arr->Data[arr->Count++];
    *slot = {};
    return slot;
}

template <typename T> T SArray_Pop(SArray<T>* arr)
{
    S_FAIL_IF(arr->Count == 0);
    return arr->Data[--arr->Count];
}

template <typename T> void SArray_Clear(SArray<T>* arr) { arr->Count = 0; }

template <typename T> T* SArray_Last(SArray<T>* arr) { return arr->Count > 0 ? &arr->Data[arr->Count - 1] : nullptr; }

template <typename T> T* SArray_Get(SArray<T>* arr, u32 index) { return index < arr->Count ? &arr->Data[index] : nullptr; }

template <typename T> void SArray_RemoveAt(SArray<T>* arr, u32 index)
{
    S_FAIL_IF(arr->Count == 0 || index >= arr->Count);
    if (index < arr->Count - 1)
    {
        memmove(&arr->Data[index], &arr->Data[index + 1], sizeof(T) * (arr->Count - 1 - index));
    }
    arr->Count--;
}

// O(1), but moves the last item into the hole, so the order is lost.
template <typename T> void SArray_SwapRemove(SArray<T>* arr, u32 index)
{
    S_FAIL_IF(arr->Count == 0 || index >= arr->Count);
    if (index < arr->Count - 1)
    {
        arr->Data[index] = arr->Data[arr->Count - 1];
    }
    arr->Count--;
}

template <typename T> void SArray_Shift(SArray<T>* arr, u32 fromIndex, u32 toIndex)
{
    if (fromIndex == toIndex || fromIndex >= arr->Count || toIndex >= arr->Count)
    {
        return;
    }

    T temp = arr->Data[fromIndex];
    if (fromIndex < toIndex)
    {
        for (u32 i = fromIndex; i < toIndex; i++)
        {
            arr->Data[i] = arr->Data[i + 1];
        }
    }
    else
    {
        for (u32 i = fromIndex; i > toIndex; i--)
        {
            arr->Data[i] = arr->Data[i - 1];
        }
    }
    arr->Data[toIndex] = temp;
}

template <typename T> void SArray_Reserve(SArray<T>* arr, u32 minCapacity)
{
    if (arr->Capacity < minCapacity)
    {
        SArrayInternal::Grow(arr, minCapacity);
    }
}

template <typename T, typename Less> void SArray_Sort(T* data, u32 count, Less&& less)
{
    if (count < 2) return;
    u32 ordered = 1;
    while (ordered < count && !less(data[ordered], data[ordered - 1])) ordered++;
    if (ordered == count) return;
    const auto sift = [&](u32 root, u32 end)
    {
        T value = data[root];
        while (root < end / 2)
        {
            u32 child = root * 2 + 1;
            if (child + 1 < end && less(data[child], data[child + 1])) child++;
            if (!less(value, data[child])) break;
            data[root] = data[child];
            root = child;
        }
        data[root] = value;
    };
    for (u32 root = count / 2; root > 0;) sift(--root, count);
    for (u32 end = count - 1; end > 0; end--)
    {
        T value = data[0];
        data[0] = data[end];
        data[end] = value;
        sift(0, end);
    }
}

template <typename T> bool SArray_ShrinkOwned(SArray<T>* arr, u32 newCapacity)
{
    if (!arr || !arr->OwnedArena || newCapacity >= arr->Capacity) return false;
    if (newCapacity < arr->Count) newCapacity = arr->Count;
    if (newCapacity == 0) newCapacity = 1;

    T* oldData = arr->Data;
    const u32 savedCount = arr->Count;

    SArena_Reset(arr->OwnedArena);
    T* newData = (T*)SArena_Alloc(arr->OwnedArena, sizeof(T) * newCapacity, alignof(T));
    if (savedCount > 0 && newData != oldData)
    {
        memmove(newData, oldData, sizeof(T) * savedCount);
    }

    arr->Data = newData;
    arr->Capacity = newCapacity;
    SArena_DecommitAbove(arr->OwnedArena, arr->OwnedArena->Used);
    return true;
}

// Frees an SArray_MakeOwned array's reservation and empties the array. Its arena header stays in
// the parent arena, which reclaims it with everything else.
template <typename T> void SArray_ReleaseOwned(SArray<T>* arr)
{
    if (!arr || !arr->OwnedArena) return;
    SArena_Release(arr->OwnedArena);
    *arr = {};
}
