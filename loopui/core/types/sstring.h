#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/utils.h"
#include "loopui/core/compiler.h"

#include <string.h> // memcpy / memmove

// SString — an arena-allocated, mutable string, editable in place (text inputs, per-frame
// labels). It is a handle: copying an SString copies the pointer, not the characters.
//
// A string is either fixed or growable, decided at construction:
//
//   SString_MakeEmpty / SString_Make  — fixed capacity in a caller-supplied arena. Overflowing
//                                       one is a programming error and fails fast, unchanged.
//   SString_MakeGrowable              — grows on demand, bounded only by its reservation.
//
// A growable string owns a private arena and is the sole allocation in it, so growth only
// commits more pages: Data never moves and a growable string is never reallocated. That is
// load-bearing rather than an optimization — SString is handed out by value all over the UI and
// cached across a frame, so a reallocating growth would dangle every one of those copies.
//
// Distinct from the SStr_* helpers in schar.h, which act on borrowed const SChar*
// buffers. SString means the framework owns the storage; SStr_* means somebody else does.

// Copies a string literal, S("..."), taking its length from the literal's type. It takes only an
// array: a const SChar* does not compile, since its size would be the pointer's. Copy a string
// held through a pointer with SString_FromCStr.
#define SString_Literal(arena, str) SStringInternal::FromLiteral(arena, str)

// Reservations cost address space, not memory — pages are committed only as the text grows.
inline constexpr size_t SString_DefaultGrowableReserve = 64ULL * 1024 * 1024;

// Internal.
struct SStringData
{
    SArena* OwnedArena; // non-null only for a growable string, which owns it exclusively
    u32 Length;
    u32 Capacity;

    // Bumped by every mutation, so a consumer can detect "did this text change?" in O(1) rather
    // than hashing the buffer. TextCore's layout relies on it.
    u32 Revision;

    // The flexible array member means the implicit copy constructor silently ignores the
    // character data — never copy an SStringData by value.
    S_FLEXIBLE_ARRAY_BEGIN
    SChar Base[];
    S_FLEXIBLE_ARRAY_END
};

struct SString
{
    SStringData* Data;
};

// Returns false if the string is fixed, or if its reservation is exhausted. `minCapacity`
// includes the terminator.
inline bool SString_Reserve(SString str, u32 minCapacity)
{
    S_FAIL_IF(str.Data == nullptr);
    SStringData* data = str.Data;

    if (minCapacity <= data->Capacity) return true;
    if (!data->OwnedArena) return false;

    SArena* arena = data->OwnedArena;

    // Geometric growth, so repeated appends do not commit a page at a time.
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

    size_t needed = sizeof(SStringData) + (size_t)newCapacity * sizeof(SChar);
    if (needed > arena->Reserved)
    {
        // Fall back to exactly what was asked for before giving up: a geometric step may
        // overshoot a reservation that could still satisfy the request.
        needed = sizeof(SStringData) + (size_t)minCapacity * sizeof(SChar);
        if (needed > arena->Reserved) return false;
        newCapacity = minCapacity;
    }

    SArena_CommitWithoutUsing(arena, needed, alignof(SStringData));

    // Commit granularity rounds up, so claim the whole committed region rather than leaving a
    // sliver unused and re-committing on the next insert.
    size_t usable = (arena->Committed - sizeof(SStringData)) / sizeof(SChar);
    if (usable > 0xFFFFFFFFu) usable = 0xFFFFFFFFu;
    if ((u32)usable > newCapacity) newCapacity = (u32)usable;

    SArena_AddBytesUsed(arena, ((size_t)newCapacity - data->Capacity) * sizeof(SChar));
    data->Capacity = newCapacity;
    return true;
}

// Fails fast when a fixed string would overflow.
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

    inline SString MakeGrowableInOwnedArena(SArena* owned, u32 initialCapacity, size_t reserveBytes)
    {
        S_FAIL_IF(!owned || owned->Base);
        if (initialCapacity == 0) initialCapacity = 64;
        *owned = SArena_MakeWithReserve(reserveBytes);

        SString result;
        result.Data = (SStringData*)SArena_Alloc(owned, sizeof(SStringData) + sizeof(SChar) * initialCapacity, alignof(SStringData));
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
    SString result;
    result.Data = (SStringData*)SArena_Alloc(arena, sizeof(SStringData) + sizeof(SChar) * capacity, alignof(SStringData));
    result.Data->OwnedArena = nullptr;
    result.Data->Length = 0;
    result.Data->Capacity = capacity;
    result.Data->Revision = 0;
    result.Data->Base[0] = u'\0';
    return result;
}

// `initialCapacity` is only a starting point; `reserveBytes` is the real ceiling. The arena
// struct lives in the parent arena and the reservation is private to this string, exactly as
// SArray_MakeOwned does for arrays.
inline SString SString_MakeGrowable(SArena* parentArena, u32 initialCapacity, size_t reserveBytes = SString_DefaultGrowableReserve)
{
    S_FAIL_IF(parentArena == nullptr);
    SArena* owned = SArena_PushAndZeroStruct(parentArena, SArena);
    return SStringInternal::MakeGrowableInOwnedArena(owned, initialCapacity, reserveBytes);
}

// No-op for a fixed string, whose storage belongs to the arena it was allocated from.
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

    // memmove rather than a per-character loop: this runs on every deletion, and the tail of a
    // large document is far too much to copy one unit at a time.
    u32 tailCount = data->Length - endOffset;
    if (tailCount > 0)
    {
        memmove(data->Base + startOffset, data->Base + endOffset, tailCount * sizeof(SChar));
    }
    data->Length -= removeCount;
    data->Base[data->Length] = u'\0';
    data->Revision++;
}
