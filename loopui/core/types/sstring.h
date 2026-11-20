#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/utils.h"
#include "loopui/core/compiler.h"

#include <string.h>

// A handle: copying an SString copies the pointer, not the characters. A growable string never
// moves its data, since copies are kept across a frame.

#define SString_Literal(arena, str) SStringInternal::FromLiteral(arena, str)

inline constexpr size_t SString_DefaultGrowableReserve = 64ULL * 1024 * 1024;

struct SStringData
{
    SArena* OwnedArena;
    u32 Length;
    u32 Capacity;

    u32 Revision;

    S_FLEXIBLE_ARRAY_BEGIN
    SChar Base[];
    S_FLEXIBLE_ARRAY_END
};

struct SString
{
    SStringData* Data;
};

inline bool SString_Reserve(SString str, u32 minCapacity)
{
    S_FAIL_IF(str.Data == nullptr);
    SStringData* data = str.Data;

    if (minCapacity <= data->Capacity) return true;
    if (!data->OwnedArena) return false;

    SArena* arena = data->OwnedArena;
    // The data follows the arena's own header when SString_MakeGrowable made it.
    const size_t start = (size_t)((u8*)data - (u8*)arena->Base) + sizeof(SStringData);

    u32 newCapacity = data->Capacity < 64 ? 64 : data->Capacity;
    while (newCapacity < minCapacity)
    {
        if (newCapacity > (0xFFFFFFFFu / 2))
        {
            newCapacity = minCapacity;
            break;
        }
        newCapacity *= 2;
    }

    size_t needed = start + (size_t)newCapacity * sizeof(SChar);
    if (needed > arena->Reserved)
    {
        needed = start + (size_t)minCapacity * sizeof(SChar);
        if (needed > arena->Reserved) return false;
        newCapacity = minCapacity;
    }

    SArena_CommitWithoutUsing(arena, needed, alignof(SStringData));

    size_t usable = (arena->Committed - start) / sizeof(SChar);
    if (usable > 0xFFFFFFFFu) usable = 0xFFFFFFFFu;
    if ((u32)usable > newCapacity) newCapacity = (u32)usable;

    SArena_AddBytesUsed(arena, ((size_t)newCapacity - data->Capacity) * sizeof(SChar));
    data->Capacity = newCapacity;
    return true;
}

inline void SString_EnsureRoom(SString str, u32 additional)
{
    S_FAIL_IF(str.Data == nullptr);
    SStringData* data = str.Data;
    if (data->OwnedArena)
    {
        S_FAIL_IF(additional > 0xFFFFFFFFu - data->Length - 1);
        S_FAIL_IF(!SString_Reserve(str, data->Length + additional + 1));
        return;
    }
    S_FAIL_IF(data->Length + additional >= data->Capacity);
}

namespace SStringInternal
{
    inline void AppendCounted(SString str, const SChar* chars, u32 length)
    {
        S_FAIL_IF(str.Data == nullptr);
        SStringData* data = str.Data;
        SString_EnsureRoom(str, length);

        SStr_CopyRaw(data->Base + data->Length, chars, length);
        data->Length += length;
        data->Base[data->Length] = u'\0';
        data->Revision++;
    }

    inline SString MakeGrowableIn(SArena* owned, u32 initialCapacity)
    {
        if (initialCapacity == 0) initialCapacity = 64;
        SString result;
        result.Data = (SStringData*)SArena_Alloc(owned, sizeof(SStringData) + sizeof(SChar) * initialCapacity, alignof(SStringData));
        result.Data->OwnedArena = owned;
        result.Data->Length = 0;
        result.Data->Capacity = initialCapacity;
        result.Data->Revision = 0;
        result.Data->Base[0] = u'\0';
        return result;
    }

    // For a caller that keeps the arena itself, as a text input keeps its content arena.
    inline SString MakeGrowableInOwnedArena(SArena* owned, u32 initialCapacity, size_t reserveBytes)
    {
        S_FAIL_IF(!owned || owned->Base);
        *owned = SArena_MakeWithReserve(reserveBytes);
        return MakeGrowableIn(owned, initialCapacity);
    }
}

inline SString SString_MakeEmpty(SArena* arena, u32 capacity)
{
    SString result;
    result.Data = (SStringData*)SArena_Alloc(arena, sizeof(SStringData) + sizeof(SChar) * capacity, alignof(SStringData));
    result.Data->OwnedArena = nullptr;
    result.Data->Length = 0;
    result.Data->Capacity = capacity;
    result.Data->Revision = 0;
    result.Data->Base[0] = u'\0';
    return result;
}

// The arena's header is the first thing in its own reservation, so SString_Release leaves nothing
// behind in any other arena.
inline SString SString_MakeGrowable(u32 initialCapacity = 64, size_t reserveBytes = SString_DefaultGrowableReserve)
{
    SArena reservation = SArena_MakeWithReserve(reserveBytes);
    SArena* owned = SArena_PushStruct(&reservation, SArena);
    *owned = reservation;
    return SStringInternal::MakeGrowableIn(owned, initialCapacity);
}

inline void SString_Release(SString str)
{
    if (!str.Data || !str.Data->OwnedArena) return;
    SArena* owned = str.Data->OwnedArena;
    if ((void*)owned != owned->Base)
    {
        SArena_Release(owned);
        return;
    }
    // Released from a copy: the header goes with the reservation it lives in.
    SArena header = *owned;
    SArena_Release(&header);
}

inline bool SString_IsGrowable(SString str) { return str.Data != nullptr && str.Data->OwnedArena != nullptr; }

inline u32 SString_Revision(SString str) { return str.Data ? str.Data->Revision : 0; }

inline SString SString_Make(SArena* arena, u32 capacity, const SChar* chars, u32 length)
{
    SString result = SString_MakeEmpty(arena, capacity);
    SStringInternal::AppendCounted(result, chars, length);
    return result;
}

inline SString SString_FromCStr(SArena* arena, const SChar* str)
{
    u32 len = (u32)SStr_Length(str);
    return SString_Make(arena, len + 1, str, len);
}

namespace SStringInternal
{
    template <size_t N>
    inline SString FromLiteral(SArena* arena, const SChar (&str)[N])
    {
        static_assert(N > 0, "SString_Literal takes a string literal, S(\"...\")");
        return SString_Make(arena, (u32)N, str, (u32)N - 1);
    }
}

inline void SString_Clear(SString str)
{
    str.Data->Base[0] = u'\0';
    str.Data->Length = 0;
    str.Data->Revision++;
}

inline bool SString_IsEmpty(SString str) { return str.Data == nullptr || str.Data->Length == 0; }

inline u32 SString_Length(SString str) { return str.Data->Length; }

inline SChar* SString_Cstr(SString str) { return SString_IsEmpty(str) ? (SChar*)S("") : str.Data->Base; }

inline void SString_InsertChar(SString str, u32 offset, SChar c)
{
    S_FAIL_IF(str.Data == nullptr);
    SStringData* data = str.Data;
    SString_EnsureRoom(str, 1);
    S_FAIL_IF(offset > data->Length);

    for (u32 i = data->Length; i > offset; --i)
    {
        data->Base[i] = data->Base[i - 1];
    }
    data->Base[offset] = c;
    data->Length++;
    data->Base[data->Length] = u'\0';
    data->Revision++;
}

inline void SString_InsertRange(SString str, u32 offset, const SChar* text, u32 textLength)
{
    if (textLength == 0) return;
    S_FAIL_IF(str.Data == nullptr);
    SStringData* data = str.Data;
    SString_EnsureRoom(str, textLength);
    S_FAIL_IF(offset > data->Length);

    u32 charsToMove = data->Length - offset;
    if (charsToMove > 0)
    {
        memmove(data->Base + offset + textLength, data->Base + offset, charsToMove * sizeof(SChar));
    }
    memcpy(data->Base + offset, text, textLength * sizeof(SChar));
    data->Length += textLength;
    data->Base[data->Length] = u'\0';
    data->Revision++;
}

inline void SString_RemoveRange(SString str, u32 startOffset, u32 endOffset)
{
    S_FAIL_IF(str.Data == nullptr);
    SStringData* data = str.Data;

    if (startOffset > endOffset)
    {
        u32 temporary = startOffset;
        startOffset = endOffset;
        endOffset = temporary;
    }
    S_FAIL_IF(endOffset > data->Length);

    u32 removeCount = endOffset - startOffset;
    if (removeCount == 0) return;

    u32 tailCount = data->Length - endOffset;
    if (tailCount > 0)
    {
        memmove(data->Base + startOffset, data->Base + endOffset, tailCount * sizeof(SChar));
    }
    data->Length -= removeCount;
    data->Base[data->Length] = u'\0';
    data->Revision++;
}
