#pragma once

#include <cstring>

#include "loopui/core/utils.h"
#include "loopui/platform/renderer/internal/text_shaper.h"

namespace Renderer::Text::Internal
{
    template <u32 SlotCount> struct FixedHashIndex
    {
        static_assert(SlotCount > 0 && (SlotCount & (SlotCount - 1)) == 0);

        u32 Slots[SlotCount] = {};

        template <typename Matches> u32 Find(u64 hash, Matches&& matches) const
        {
            u32 slot = (u32)(hash ^ (hash >> 32)) & (SlotCount - 1);
            for (u32 probe = 0; probe < SlotCount; probe++)
            {
                const u32 encoded = Slots[slot];
                if (encoded == 0) return UINT32_MAX;
                const u32 entryIndex = encoded - 1;
                if (matches(entryIndex)) return entryIndex;
                slot = (slot + 1) & (SlotCount - 1);
            }
            return UINT32_MAX;
        }

        bool Insert(u64 hash, u32 entryIndex)
        {
            u32 slot = (u32)(hash ^ (hash >> 32)) & (SlotCount - 1);
            for (u32 probe = 0; probe < SlotCount; probe++)
            {
                if (Slots[slot] == 0)
                {
                    Slots[slot] = entryIndex + 1;
                    return true;
                }
                slot = (slot + 1) & (SlotCount - 1);
            }
            return false;
        }

        void Clear()
        {
            for (u32 slot = 0; slot < SlotCount; slot++) Slots[slot] = 0;
        }
    };

    struct ShapeCacheSpan
    {
        u32 Start;
        u32 Length;
        u16 StyleFlags;
    };

    struct ShapeCacheKey
    {
        u64 Hash = 0;
        SChar* Text = nullptr;
        SChar* Family = nullptr;
        ShapeCacheSpan* Spans = nullptr;
        u32 TextLength = 0;
        u32 SpanCount = 0;
        u16 FontSize = 0;
        u16 StyleFlags = 0;
    };

    inline u64 ShapeRequestHash(const ShapeRequest& request, const SChar* family)
    {
        u64 hash = Hash64Bytes(request.Text, request.Length * sizeof(SChar));
        hash = Hash64Bytes(family, (u32)SStr_Length(family) * sizeof(SChar), hash);
        hash = Hash64Value((u64)request.FontSize | ((u64)request.StyleFlags << 16), hash);
        for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
        {
            const StyleSpan& span = request.Spans[spanIndex];
            hash = Hash64Value((u64)span.Start | ((u64)span.Length << 32), hash);
            hash = Hash64Value(span.StyleFlags, hash);
        }
        return hash;
    }

    inline bool ShapeRequestMatches(const ShapeCacheKey& cached, const ShapeRequest& request, const SChar* family, u64 hash)
    {
        if (cached.Hash != hash || cached.TextLength != request.Length || cached.SpanCount != request.SpanCount
            || cached.FontSize != request.FontSize || cached.StyleFlags != request.StyleFlags
            || SStr_Compare(cached.Family, family) != 0
            || memcmp(cached.Text, request.Text, (size_t)request.Length * sizeof(SChar)) != 0)
        {
            return false;
        }
        for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
        {
            const ShapeCacheSpan& a = cached.Spans[spanIndex];
            const StyleSpan& b = request.Spans[spanIndex];
            if (a.Start != b.Start || a.Length != b.Length || a.StyleFlags != b.StyleFlags) return false;
        }
        return true;
    }

    inline bool StoreShapeCacheKey(
        SArena* arena, size_t budget, const ShapeRequest& request, const SChar* family, u64 hash, ShapeCacheKey* outKey)
    {
        const size_t familyLength = SStr_Length(family);
        const size_t bytes = ((size_t)request.Length + 1) * sizeof(SChar) + (familyLength + 1) * sizeof(SChar)
                             + (size_t)request.SpanCount * sizeof(ShapeCacheSpan) + alignof(SChar) * 2 + alignof(ShapeCacheSpan);
        if (bytes > budget || arena->Used > budget - bytes) return false;

        SChar* text = (SChar*)SArena_Alloc(arena, ((size_t)request.Length + 1) * sizeof(SChar), alignof(SChar));
        memcpy(text, request.Text, (size_t)request.Length * sizeof(SChar));
        text[request.Length] = 0;

        SChar* familyCopy = (SChar*)SArena_Alloc(arena, (familyLength + 1) * sizeof(SChar), alignof(SChar));
        memcpy(familyCopy, family, familyLength * sizeof(SChar));
        familyCopy[familyLength] = 0;

        ShapeCacheSpan* spans = request.SpanCount
                                    ? (ShapeCacheSpan*)SArena_Alloc(
                                          arena, (size_t)request.SpanCount * sizeof(ShapeCacheSpan), alignof(ShapeCacheSpan))
                                    : nullptr;
        for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
        {
            spans[spanIndex] = {request.Spans[spanIndex].Start, request.Spans[spanIndex].Length, request.Spans[spanIndex].StyleFlags};
        }

        *outKey = {hash, text, familyCopy, spans, request.Length, request.SpanCount, request.FontSize, request.StyleFlags};
        return true;
    }
}
