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

namespace SStringInternal
{
    inline bool ResizeCapacity(SStringData* data, u32 capacity)
    {
        if (!data->OwnedArena || capacity <= data->Length) return false;
        // The string is the only allocation in its arena, so its data never moves.
        const size_t oldBytes = sizeof(SStringData) + (size_t)data->Capacity * sizeof(SChar);
        const size_t bytes = sizeof(SStringData) + (size_t)capacity * sizeof(SChar);
        if (!SArena_Extend(data->OwnedArena, data, oldBytes, bytes)) return false;
        if (capacity < data->Capacity) SArena_Trim(data->OwnedArena, bytes);
        data->Capacity = capacity;
        return true;
    }
}

inline bool SString_Reserve(SString str, u32 minCapacity)
{
    S_FAIL_IF(str.Data == nullptr);
    SStringData* data = str.Data;

    if (minCapacity <= data->Capacity) return true;
    if (!data->OwnedArena) return false;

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

    return SStringInternal::ResizeCapacity(data, newCapacity)
        || (newCapacity != minCapacity && SStringInternal::ResizeCapacity(data, minCapacity));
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
    S_FAIL_IF(additional >= data->Capacity || data->Length >= data->Capacity - additional);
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
        result.Data = (SStringData*)SArena_AllocRaw(owned, sizeof(SStringData) + sizeof(SChar) * initialCapacity, alignof(SStringData));
        result.Data->OwnedArena = owned;
        result.Data->Length = 0;
        result.Data->Capacity = initialCapacity;
        result.Data->Revision = 0;
        result.Data->Base[0] = u'\0';
        return result;
    }
}

inline SString SString_MakeEmpty(SArena* arena, u32 capacity)
{
    if (capacity == 0) capacity = 1;
    SString result;
    result.Data = (SStringData*)SArena_AllocRaw(arena, sizeof(SStringData) + sizeof(SChar) * capacity, alignof(SStringData));
    result.Data->OwnedArena = nullptr;
    result.Data->Length = 0;
    result.Data->Capacity = capacity;
    result.Data->Revision = 0;
    result.Data->Base[0] = u'\0';
    return result;
}

// A string in an arena of its own, which SString_Release frees. Its characters never move.
inline SString SString_MakeGrowable(u32 initialCapacity = 64, size_t reserveBytes = SString_DefaultGrowableReserve)
{
    return SStringInternal::MakeGrowableIn(SArena_Create({ .Name = "string", .Reserve = reserveBytes }), initialCapacity);
}

inline void SString_Release(SString str)
{
    if (!str.Data || !str.Data->OwnedArena) return;
    SArena_Release(str.Data->OwnedArena);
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

inline SChar* SString_Cstr(SString str) { return SString_IsEmpty(str) ? (SChar*)LOOPUI_S("") : str.Data->Base; }

inline bool SString_EqualsIgnoreCaseAscii(SString a, const SChar* b, u32 bLength)
{
    const u32 aLength = SString_IsEmpty(a) ? 0 : SString_Length(a);
    return SStr_EqualsCountedIgnoreCaseAscii(SString_Cstr(a), aLength, b, bLength);
}

inline bool SString_ContainsIgnoreCaseAscii(SString haystack, SString needle)
{
    const u32 needleLength = SString_IsEmpty(needle) ? 0 : SString_Length(needle);
    if (needleLength == 0) return true;
    const u32 haystackLength = SString_IsEmpty(haystack) ? 0 : SString_Length(haystack);
    return SStr_ContainsCountedIgnoreCaseAscii(SString_Cstr(haystack), haystackLength, SString_Cstr(needle), needleLength);
}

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

namespace SStringInternal
{
    inline void ReplaceRange(SString str, u32 start, u32 end, const SChar* text, u32 length)
    {
        SStringData* data = str.Data;
        S_FAIL_IF(!data || start > end || end > data->Length);
        const u32 removed = end - start;
        if (!removed && !length) return;
        if (length > removed) SString_EnsureRoom(str, length - removed);
        if (removed != length && end < data->Length)
            memmove(data->Base + start + length, data->Base + end, (size_t)(data->Length - end) * sizeof(SChar));
        if (length) memcpy(data->Base + start, text, (size_t)length * sizeof(SChar));
        data->Length = data->Length - removed + length;
        data->Base[data->Length] = u'\0';
        data->Revision++;
    }
}

inline void SString_InsertRange(SString str, u32 offset, const SChar* text, u32 textLength)
{
    if (textLength) SStringInternal::ReplaceRange(str, offset, offset, text, textLength);
}

inline void SString_RemoveRange(SString str, u32 startOffset, u32 endOffset)
{
    SStringInternal::ReplaceRange(str, LoopUI::Min(startOffset, endOffset), LoopUI::Max(startOffset, endOffset), nullptr, 0);
}
