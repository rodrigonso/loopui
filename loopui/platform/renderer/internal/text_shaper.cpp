#include "loopui/pch.h"
#include "loopui/platform/renderer/internal/text_shaper.h"
#include "loopui/core/perf_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/text_cache.h"
#include "loopui/platform/renderer/internal/text_policy.h"

namespace Renderer::Text
{
    namespace
    {
        u32 LogicalClusterLowerBound(const ShapedText& text, u32 position)
        {
            if (!text.LogicalClusters) return 0;
            u32 low = 0;
            u32 high = text.ClusterCount;
            while (low < high)
            {
                const u32 mid = low + (high - low) / 2;
                const ShapedCluster& cluster = text.Clusters[text.LogicalClusters[mid]];
                if (cluster.TextStart + cluster.TextLength <= position) low = mid + 1;
                else high = mid;
            }
            return low;
        }

        const ShapedCluster& LogicalClusterAt(const ShapedText& text, u32 logicalIndex)
        {
            const u32 clusterIndex = text.LogicalClusters ? text.LogicalClusters[logicalIndex] : logicalIndex;
            return text.Clusters[clusterIndex];
        }

        u32 ClusterEnd(const ShapedText& text, const ShapedCluster& cluster)
        {
            return min(text.TextLength, cluster.TextStart + cluster.TextLength);
        }

        u32 HitTestPosition(const ShapedText& text, u32 start, u32 end, f32 position)
        {
            const ShapedCluster* leftmost = nullptr;
            const ShapedCluster* rightmost = nullptr;
            const ShapedCluster* hit = nullptr;

            const u32 first = LogicalClusterLowerBound(text, start);
            for (u32 logicalIndex = first; logicalIndex < text.ClusterCount; logicalIndex++)
            {
                const ShapedCluster& cluster = LogicalClusterAt(text, logicalIndex);
                const u32 clusterEnd = ClusterEnd(text, cluster);
                if (text.LogicalClusters && cluster.TextStart >= end) break;
                if (clusterEnd <= start || cluster.TextStart >= end) continue;

                if (!leftmost || cluster.X < leftmost->X) leftmost = &cluster;
                if (!rightmost || cluster.X + cluster.Advance > rightmost->X + rightmost->Advance)
                {
                    rightmost = &cluster;
                }
                if (!hit && position >= cluster.X && position < cluster.X + cluster.Advance)
                {
                    hit = &cluster;
                }
            }

            if (!leftmost || !rightmost) return start;
            if (position <= leftmost->X)
            {
                const u32 boundary = (leftmost->BidiLevel & 1) ? ClusterEnd(text, *leftmost) : leftmost->TextStart;
                return max(start, min(boundary, end));
            }
            if (position >= rightmost->X + rightmost->Advance)
            {
                const u32 boundary = (rightmost->BidiLevel & 1) ? rightmost->TextStart : ClusterEnd(text, *rightmost);
                return max(start, min(boundary, end));
            }
            if (hit)
            {
                bool trailing = position >= hit->X + hit->Advance * 0.5f;
                if ((hit->BidiLevel & 1) != 0) trailing = !trailing;
                const u32 boundary = trailing ? ClusterEnd(text, *hit) : hit->TextStart;
                return max(start, min(boundary, end));
            }
            return (rightmost->BidiLevel & 1) ? start : end;
        }

        constexpr size_t c_shapeCacheBudget = 4u * 1024u * 1024u;
        constexpr u32 c_shapeCacheCapacity = 1024;
        constexpr u32 c_shapeCacheIndexCapacity = c_shapeCacheCapacity * 2;

        struct CachedShape
        {
            Internal::ShapeCacheKey Key;
            ShapedText Shaped;
        };

        struct ShapeCache
        {
            SArena Arena;
            CachedShape Entries[c_shapeCacheCapacity];
            Internal::FixedHashIndex<c_shapeCacheIndexCapacity> Index;
            u32 Count;
            u32 FilledFrame;
            bool ResetPending;
        };

        ShapeCache g_shapeCache = {};

        template <typename T> T* CopyArray(SArena* arena, const T* source, size_t count)
        {
            if (!source || count == 0) return nullptr;
            T* copy = (T*)SArena_Alloc(arena, count * sizeof(T), alignof(T));
            memcpy(copy, source, count * sizeof(T));
            return copy;
        }

        void Copy(const ShapedText& source, SArena* arena, ShapedText* outText)
        {
            *outText = source;
            outText->Glyphs = CopyArray(arena, source.Glyphs, source.GlyphCount);
            outText->Clusters = CopyArray(arena, source.Clusters, source.ClusterCount);
            outText->LogicalClusters = CopyArray(arena, source.LogicalClusters, source.ClusterCount);
            outText->Runs = CopyArray(arena, source.Runs, source.RunCount);
            outText->CaretOffsets = CopyArray(arena, source.CaretOffsets, (size_t)source.TextLength + 1);
            Backend::RetainOwner(source.BackendOwner);
            outText->OwnsBackendOwner = true;
        }

        u32 CurrentFrame() { return g_frameState ? g_frameState->FrameCounter : 0; }

        void ResetCache()
        {
            for (u32 i = 0; i < g_shapeCache.Count; i++) Backend::ReleaseOwner(g_shapeCache.Entries[i].Shaped.BackendOwner);
            g_shapeCache.Index.Clear();
            g_shapeCache.Count = 0;
            g_shapeCache.ResetPending = false;
            SArena_ResetAndDecommit(&g_shapeCache.Arena);
        }

        bool ShapeUncached(const ShapeRequest& request, SArena* arena, ShapedText* outText)
        {
            Perf::CountText(Perf::Counter::TextShaped);
            return Backend::Shape(request, arena, outText);
        }

        void Borrow(CachedShape& cached, ShapedText* outText)
        {
            BindGlyphRecords(&cached.Shaped);
            *outText = cached.Shaped;
            outText->OwnsBackendOwner = false;
        }
    }

    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText)
    {
        if (!outText) return false;
        *outText = {};
        if (!arena || !request.Text || request.Length == 0) return true;
        Perf::CountText(Perf::Counter::TextRequests);

        if (g_shapeCache.ResetPending && g_shapeCache.FilledFrame != CurrentFrame())
        {
            Perf::Count(Perf::Counter::TextCacheResets);
            ResetCache();
        }

        ShapeRequest normalized = request;
        normalized.FontFamily = TextPolicy::ResolveFamily(request.FontFamily);
        normalized.FontSize = TextPolicy::ResolveSize(request.FontSize);
        if (!normalized.Spans) normalized.SpanCount = 0;

        const u64 hash = Internal::ShapeRequestHash(normalized, normalized.FontFamily);
        const u32 cachedIndex = g_shapeCache.Index.Find(hash, [&](u32 entryIndex)
        {
            return Internal::ShapeRequestMatches(g_shapeCache.Entries[entryIndex].Key, normalized, normalized.FontFamily, hash);
        });
        if (cachedIndex != UINT32_MAX)
        {
            Borrow(g_shapeCache.Entries[cachedIndex], outText);
            return true;
        }

        constexpr size_t perUnit = sizeof(ShapedGlyph) + sizeof(ShapedCluster) + sizeof(u32) + sizeof(ShapedRun) + sizeof(f32) + sizeof(SChar);
        if (normalized.Length > (c_shapeCacheBudget - 4096) / perUnit) return ShapeUncached(normalized, arena, outText);
        const size_t estimatedBytes = (size_t)normalized.Length * perUnit + (size_t)normalized.SpanCount * sizeof(StyleSpan) + 4096;

        if (!g_shapeCache.Arena.Base) g_shapeCache.Arena = SArena_MakeSmall("shape cache");
        if (g_shapeCache.Count == c_shapeCacheCapacity || g_shapeCache.Arena.Used + estimatedBytes > c_shapeCacheBudget)
        {
            if (!g_shapeCache.ResetPending)
            {
                g_shapeCache.ResetPending = true;
                g_shapeCache.FilledFrame = CurrentFrame();
            }
            return ShapeUncached(normalized, arena, outText);
        }

        // A shape that can't be cached gives back what it took from the cache.
        const SArenaMark cacheStart = SArena_Mark(&g_shapeCache.Arena);
        ShapedText shaped = {};
        if (!ShapeUncached(normalized, &g_shapeCache.Arena, &shaped))
        {
            SArena_PopTo(cacheStart);
            return false;
        }

        const u32 entryIndex = g_shapeCache.Count;
        CachedShape& cached = g_shapeCache.Entries[entryIndex];
        if (!Internal::StoreShapeCacheKey(&g_shapeCache.Arena, c_shapeCacheBudget, normalized, normalized.FontFamily, hash, &cached.Key))
        {
            Copy(shaped, arena, outText);
            Backend::ReleaseOwner(shaped.BackendOwner);
            SArena_PopTo(cacheStart);
            return true;
        }

        g_shapeCache.Count++;
        cached.Shaped = shaped;
        S_FAIL_IF(!g_shapeCache.Index.Insert(hash, entryIndex));
        Borrow(cached, outText);
        return true;
    }

    bool ShapeOwned(const ShapeRequest& request, SArena* arena, ShapedText* outText)
    {
        ShapedText view = {};
        if (!Shape(request, arena, &view))
        {
            if (outText) *outText = {};
            return false;
        }
        if (view.OwnsBackendOwner) *outText = view;
        else Copy(view, arena, outText);
        return true;
    }

    void Release(ShapedText* text)
    {
        if (!text) return;
        if (text->OwnsBackendOwner) Backend::ReleaseOwner(text->BackendOwner);
        *text = {};
    }

    void ClearCache()
    {
        ResetCache();
        SArena_Release(&g_shapeCache.Arena);
    }
    void BindGlyphRecords(ShapedText* text)
    {
        if (!text) return;
        const u32 generation = GlyphAtlas::GetGlyphRecordGeneration();
        if (text->RasterGeneration == generation) return;

        u32 sizeRun = UINT32_MAX;
        u16 physicalSize64 = 0;
        ShapedGlyph* glyphs = text->Glyphs;
        const ShapedRun* runs = text->Runs;
        for (u32 i = 0; i < text->GlyphCount; i++)
        {
            ShapedGlyph& glyph = glyphs[i];
            if (glyph.RunIndex >= text->RunCount)
            {
                glyph.RecordId = GlyphAtlas::InvalidGlyphRecord;
                continue;
            }
            if (glyph.RunIndex != sizeRun)
            {
                sizeRun = glyph.RunIndex;
                physicalSize64 = Backend::PhysicalSize64(runs[sizeRun]);
            }
            glyph.RecordId = GlyphAtlas::ResolveGlyphRecord(runs[sizeRun].FontId, glyph.GlyphIndex, physicalSize64);
        }
        text->RasterGeneration = generation;
    }

    u32 HitTestRange(const ShapedText& text, u32 start, u32 length, f32 x)
    {
        start = min(start, text.TextLength);
        const u32 end = min(text.TextLength, start + min(length, text.TextLength - start));
        if (start == end || text.ClusterCount == 0) return start;

        f32 left = 0.0f;
        f32 right = 0.0f;
        RangeBounds(text, start, end - start, &left, &right);
        return HitTestPosition(text, start, end, left + max(x, 0.0f));
    }

    void RangeBounds(const ShapedText& text, u32 start, u32 length, f32* outLeft, f32* outRight)
    {
        if (!outLeft || !outRight) return;

        start = min(start, text.TextLength);
        const u32 end = min(text.TextLength, start + min(length, text.TextLength - start));
        f32 left = text.CaretOffsets ? text.CaretOffsets[start] : 0.0f;
        f32 right = text.CaretOffsets ? text.CaretOffsets[end] : left;
        if (right < left)
        {
            const f32 swap = left;
            left = right;
            right = swap;
        }

        bool found = false;
        const u32 first = LogicalClusterLowerBound(text, start);
        for (u32 logicalIndex = first; logicalIndex < text.ClusterCount; logicalIndex++)
        {
            const ShapedCluster& cluster = LogicalClusterAt(text, logicalIndex);
            const u32 clusterEnd = ClusterEnd(text, cluster);
            if (text.LogicalClusters && cluster.TextStart >= end) break;
            if (clusterEnd <= start || cluster.TextStart >= end) continue;
            left = found ? min(left, cluster.X) : cluster.X;
            right = found ? max(right, cluster.X + cluster.Advance) : cluster.X + cluster.Advance;
            found = true;
        }

        *outLeft = left;
        *outRight = max(left, right);
    }

    namespace Internal
    {
        void AllocateShapeStorage(SArena* arena, u32 glyphCount, u32 clusterCount, u32 runCount, u32 textLength, bool allocateCaretOffsets,
            ShapedText* shaped)
        {
            shaped->Glyphs =
                glyphCount ? (ShapedGlyph*)SArena_Alloc(arena, (size_t)glyphCount * sizeof(ShapedGlyph), alignof(ShapedGlyph)) : nullptr;
            shaped->Clusters = clusterCount
                                   ? (ShapedCluster*)SArena_Alloc(arena, (size_t)clusterCount * sizeof(ShapedCluster), alignof(ShapedCluster))
                                   : nullptr;
            shaped->LogicalClusters = clusterCount ? (u32*)SArena_Alloc(arena, (size_t)clusterCount * sizeof(u32), alignof(u32)) : nullptr;
            shaped->Runs = runCount ? (ShapedRun*)SArena_Alloc(arena, (size_t)runCount * sizeof(ShapedRun), alignof(ShapedRun)) : nullptr;
            shaped->CaretOffsets =
                allocateCaretOffsets ? (f32*)SArena_Alloc(arena, ((size_t)textLength + 1) * sizeof(f32), alignof(f32)) : nullptr;
        }

        void FinalizeClusters(ShapedText* shaped)
        {
            if (!shaped || shaped->ClusterCount == 0 || !shaped->Clusters || !shaped->LogicalClusters) return;
            if (shaped->ClusterCount > 1)
            {
                std::stable_sort(shaped->Clusters, shaped->Clusters + shaped->ClusterCount,
                    [](const ShapedCluster& left, const ShapedCluster& right)
                    {
                        if (left.X != right.X) return left.X < right.X;
                        if (left.Advance != right.Advance) return left.Advance < right.Advance;
                        return left.TextStart < right.TextStart;
                    });
            }
            for (u32 i = 0; i < shaped->ClusterCount; i++) shaped->LogicalClusters[i] = i;
            if (shaped->ClusterCount > 1)
            {
                std::sort(shaped->LogicalClusters, shaped->LogicalClusters + shaped->ClusterCount,
                    [shaped](u32 a, u32 b)
                    {
                        const ShapedCluster& left = shaped->Clusters[a];
                        const ShapedCluster& right = shaped->Clusters[b];
                        return left.TextStart < right.TextStart
                               || (left.TextStart == right.TextStart && left.TextLength < right.TextLength);
                    });
            }
        }
    }
}
