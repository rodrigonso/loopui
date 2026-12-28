#include "loopui/pch_platform.h"
#include "loopui/renderer/internal/text.h"

#include "loopui/core/perf_internal.h"
#include "loopui/core/utils.h"
#include "loopui/renderer/icons/icons_internal.h"
#include "loopui/renderer/image.h"
#include "loopui/renderer/internal/draw_list.h"
#include "loopui/renderer/internal/glyph_atlas.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/renderer/family.h"
#include <algorithm>

namespace Renderer
{
    u32 GetFontMetricsGeneration() { return GlyphAtlas::GetMetricsGeneration(); }

    namespace
    {
        constexpr u16 c_fallbackFontSize = 14;
        constexpr u32 c_maxDrawnTextLength = 4096;
        constexpr SChar c_ellipsis = u'\u2026';

        f32 ResolveOriginX(Physical::Rect rect, f32 drawWidth, u8 horizontal)
        {
            const f32 rectWidth = (f32)(rect.Right - rect.Left);
            if (horizontal == 1) return (f32)rect.Left + (rectWidth - drawWidth) / 2.0f;
            if (horizontal == 2) return (f32)rect.Left + rectWidth - drawWidth;
            return (f32)rect.Left;
        }

        f32 ResolveBaselineY(Physical::Rect rect, const FontMetrics& metrics, u8 vertical)
        {
            const f32 top = (f32)rect.Top;
            const f32 rectHeight = (f32)(rect.Bottom - rect.Top);

            if (vertical == 1)
            {
                const f32 internalLeading = metrics.Ascent - metrics.CapHeight;
                const f32 baselineCorrection = (internalLeading - metrics.Descent - metrics.Leading) / 2.0f;
                return top + (rectHeight - metrics.LineHeight) / 2.0f + metrics.Ascent - baselineCorrection;
            }
            if (vertical == 2)
            {
                return top + rectHeight - metrics.Descent - metrics.Leading;
            }
            return top + metrics.Ascent;
        }

        f32 ResolveIconBaselineY(Physical::Rect rect, const FontMetrics& metrics, u8 vertical)
        {
            if (vertical == 1)
            {
                return (f32)rect.Top + ((f32)(rect.Bottom - rect.Top) - metrics.LineHeight) / 2.0f + metrics.Ascent;
            }
            return ResolveBaselineY(rect, metrics, vertical);
        }

        bool HasDecoration(u8 decorations)
        {
            return Text::SanitizeDecorations(decorations) != 0;
        }

        InlineMetrics ResolveInlineBox(Physical::Size lineBox, const FontMetrics& contentFace, bool isIcon)
        {
            const Physical::Rect box = { 0, 0, (i32)lineBox.Width, (i32)lineBox.Height };
            const f32 baseline = isIcon ? ResolveIconBaselineY(box, contentFace, 1) : ResolveBaselineY(box, contentFace, 1);
            return { lineBox, Text::SaturateDimension(baseline) };
        }

        InlineMetrics ResolveTextBox(Physical::Size natural, const FontMetrics& contentFace, const FontMetrics& strutFace)
        {
            return ResolveInlineBox({ natural.Width, max(natural.Height, (u32)Text::SaturateDimension(strutFace.LineHeight)) }, contentFace, false);
        }

        InlineMetrics ResolveIconBox(u32 width, const FontMetrics& contentFace, const FontMetrics& strutFace)
        {
            return ResolveInlineBox({ width, Text::SaturateDimension(strutFace.LineHeight) }, contentFace, true);
        }

        FontMetrics ScaleMetrics(const FontMetrics& metrics, f32 scale)
        {
            return {
                metrics.CharWidth * scale,
                metrics.SpaceWidth * scale,
                metrics.LineHeight * scale,
                metrics.Ascent * scale,
                metrics.Descent * scale,
                metrics.Leading * scale,
                metrics.CapHeight * scale,
                metrics.UnderlineOffset * scale,
                metrics.UnderlineThickness * scale,
                metrics.StrikethroughOffset * scale,
                metrics.StrikethroughThickness * scale,
            };
        }

        void ScaleShape(Text::ShapedText& shaped, f32 scale)
        {
            if (scale == 1.0f) return;
            for (u32 i = 0; i < shaped.GlyphCount; i++)
            {
                shaped.Glyphs[i].X *= scale;
                shaped.Glyphs[i].Y *= scale;
            }
            for (u32 i = 0; i < shaped.ClusterCount; i++)
            {
                shaped.Clusters[i].X *= scale;
                shaped.Clusters[i].Advance *= scale;
            }
            for (u32 i = 0; i < shaped.RunCount; i++)
            {
                shaped.Runs[i].Metrics = ScaleMetrics(shaped.Runs[i].Metrics, scale);
                shaped.Runs[i].FontSize *= scale;
            }
            if (shaped.CaretOffsets)
            {
                for (u32 i = 0; i <= shaped.TextLength; i++) shaped.CaretOffsets[i] *= scale;
            }
            shaped.Width *= scale;
            shaped.PrimaryMetrics = ScaleMetrics(shaped.PrimaryMetrics, scale);
        }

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

        struct ShapeCacheKey
        {
            u64 Hash = 0;
            SChar* Text = nullptr;
            FontSpec Font = {};
            Text::StyleSpan* Spans = nullptr;
            u32 TextLength = 0;
            u32 SpanCount = 0;
        };

        FontSpec ResolvedSpanFontKey(const FontSpec& baseFont, const FontSpec& spanFont)
        {
            FontSpec resolved = Text::ResolveSpanFont(baseFont, spanFont);
            if (!spanFont.Family) resolved.Family = {};
            return resolved;
        }

        u64 ShapeRequestHash(const Text::ShapeRequest& request)
        {
            u64 hash = Hash64Bytes(request.Text, request.Length * sizeof(SChar));
            hash = Text::HashFontSpec(request.Font, hash);
            for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
            {
                const Text::StyleSpan& span = request.Spans[spanIndex];
                hash = Hash64Value((u64)span.Start | ((u64)span.Length << 32), hash);
                hash = Text::HashFontSpec(ResolvedSpanFontKey(request.Font, span.Font), hash);
            }
            return hash;
        }

        bool ShapeRequestMatches(const ShapeCacheKey& cached, const Text::ShapeRequest& request, u64 hash)
        {
            if (cached.Hash != hash || cached.TextLength != request.Length || cached.SpanCount != request.SpanCount
                || cached.Font != request.Font
                || memcmp(cached.Text, request.Text, (size_t)request.Length * sizeof(SChar)) != 0)
            {
                return false;
            }
            for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
            {
                const Text::StyleSpan& a = cached.Spans[spanIndex];
                const Text::StyleSpan& b = request.Spans[spanIndex];
                if (a.Start != b.Start || a.Length != b.Length || a.Font != ResolvedSpanFontKey(request.Font, b.Font)) return false;
            }
            return true;
        }

        bool StoreShapeCacheKey(
            SArena* arena, size_t budget, const Text::ShapeRequest& request, u64 hash, ShapeCacheKey* outKey)
        {
            const size_t bytes = ((size_t)request.Length + 1) * sizeof(SChar) + (size_t)request.SpanCount * sizeof(Text::StyleSpan)
                                 + alignof(SChar) + alignof(Text::StyleSpan);
            if (bytes > budget || arena->Used > budget - bytes) return false;

            SChar* text = SArena_PushArrayRaw<SChar>(arena, (size_t)request.Length + 1);
            memcpy(text, request.Text, (size_t)request.Length * sizeof(SChar));
            text[request.Length] = 0;

            Text::StyleSpan* spans = request.SpanCount ? SArena_PushArrayRaw<Text::StyleSpan>(arena, request.SpanCount) : nullptr;
            for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
            {
                const Text::StyleSpan& src = request.Spans[spanIndex];
                spans[spanIndex] = { src.Start, src.Length, ResolvedSpanFontKey(request.Font, src.Font) };
            }
            *outKey = { hash, text, request.Font, spans, request.Length, request.SpanCount };
            return true;
        }

        u32 LogicalClusterLowerBound(const Text::ShapedText& text, u32 position)
        {
            if (!text.LogicalClusters) return 0;
            u32 low = 0;
            u32 high = text.ClusterCount;
            while (low < high)
            {
                const u32 mid = low + (high - low) / 2;
                const Text::ShapedCluster& cluster = text.Clusters[text.LogicalClusters[mid]];
                if (cluster.TextStart + cluster.TextLength <= position) low = mid + 1;
                else high = mid;
            }
            return low;
        }

        const Text::ShapedCluster& LogicalClusterAt(const Text::ShapedText& text, u32 logicalIndex)
        {
            const u32 clusterIndex = text.LogicalClusters ? text.LogicalClusters[logicalIndex] : logicalIndex;
            return text.Clusters[clusterIndex];
        }

        u32 ClusterEnd(const Text::ShapedText& text, const Text::ShapedCluster& cluster)
        {
            return min(text.TextLength, cluster.TextStart + cluster.TextLength);
        }

        u32 HitTestPosition(const Text::ShapedText& text, u32 start, u32 end, f32 position)
        {
            const Text::ShapedCluster* leftmost = nullptr;
            const Text::ShapedCluster* rightmost = nullptr;
            const Text::ShapedCluster* hit = nullptr;

            const u32 first = LogicalClusterLowerBound(text, start);
            for (u32 logicalIndex = first; logicalIndex < text.ClusterCount; logicalIndex++)
            {
                const Text::ShapedCluster& cluster = LogicalClusterAt(text, logicalIndex);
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
            ShapeCacheKey Key;
            Text::ShapedText Shaped;
        };

        struct ShapeCache
        {
            SArena* Arena;
            CachedShape Entries[c_shapeCacheCapacity];
            FixedHashIndex<c_shapeCacheIndexCapacity> Index;
            u32 Count;
            u32 FilledFrame;
            f32 Scale;
            bool ResetPending;
        };

        ShapeCache g_shapeCache = {};

        template <typename T> T* CopyArray(SArena* arena, const T* source, size_t count)
        {
            if (!source || count == 0) return nullptr;
            return SArena_PushCopy<T>(arena, source, count);
        }

        void CopyShape(const Text::ShapedText& source, SArena* arena, Text::ShapedText* outText)
        {
            *outText = source;
            outText->Glyphs = CopyArray(arena, source.Glyphs, source.GlyphCount);
            outText->Clusters = CopyArray(arena, source.Clusters, source.ClusterCount);
            outText->LogicalClusters = CopyArray(arena, source.LogicalClusters, source.ClusterCount);
            outText->Runs = CopyArray(arena, source.Runs, source.RunCount);
            outText->CaretOffsets = CopyArray(arena, source.CaretOffsets, (size_t)source.TextLength + 1);
            Text::Backend::RetainOwner(source.BackendOwner);
            outText->OwnsBackendOwner = true;
        }

        u32 CurrentFrame() { return g_frameState ? g_frameState->FrameCounter : 0; }

        void ResetShapeCache()
        {
            for (u32 i = 0; i < g_shapeCache.Count; i++) Text::Backend::ReleaseOwner(g_shapeCache.Entries[i].Shaped.BackendOwner);
            g_shapeCache.Index.Clear();
            g_shapeCache.Count = 0;
            g_shapeCache.ResetPending = false;
            SArena_Reset(g_shapeCache.Arena);
        }

        bool ShapeUncached(const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            Perf::CountText(Perf::Counter::TextShaped);
            if (!Text::Backend::Shape(request, arena, outText)) return false;
            ScaleShape(*outText, g_frameState->DpiScale);
            return true;
        }

        void BorrowShape(CachedShape& cached, Text::ShapedText* outText)
        {
            Text::BindGlyphRecords(&cached.Shaped);
            *outText = cached.Shaped;
            outText->OwnsBackendOwner = false;
        }

        struct GlyphPlacer
        {
            bool TranslationOnly = false;
            bool CachedYValid = false;
            TextAntialiasing Antialiasing = TextAntialiasing::Grayscale;
            u32 RunStart = g_frameState->DrawList.Instances.Count;
            f32 CachedSourceY = 0.0f;
            GlyphAtlas::Placement CachedY = {};

            GlyphAtlas::Placement Resolve(f32 sourceX, f32 sourceY)
            {
                const Matrix3x2& transform = g_frameState->CurrentTransform;
                if (!TranslationOnly)
                {
                    f32 x = 0.0f;
                    f32 y = 0.0f;
                    TransformPoint(sourceX, sourceY, transform, x, y);
                    return GlyphAtlas::ResolvePlacement(x, y);
                }
                if (!CachedYValid || CachedSourceY != sourceY)
                {
                    CachedY = {};
                    GlyphAtlas::ResolvePlacementY(sourceY + transform.M32, &CachedY);
                    CachedSourceY = sourceY;
                    CachedYValid = true;
                }
                GlyphAtlas::Placement placement = CachedY;
                GlyphAtlas::ResolvePlacementX(sourceX + transform.M31, &placement);
                return placement;
            }

            void Push(const GlyphAtlas::Entry* entry, GlyphAtlas::Placement placement, u32 packedColor, bool cpuCull) const
            {
                const f32 x = (f32)(placement.BaselineX + entry->OffsetX);
                const f32 y = (f32)(placement.BaselineY + entry->OffsetY);
                DrawListPushGlyph(*entry, x, y, packedColor, Antialiasing, cpuCull);
            }

            void FinishRun()
            {
                if (Antialiasing != TextAntialiasing::Adaptive) return;
                const u32 end = g_frameState->DrawList.Instances.Count;
                if (RunStart == end) return;
                DrawListResolveRunAntialiasing(RunStart);
                RunStart = end;
            }
        };

        struct ClusterFilter
        {
            const Text::ShapedText* Shaped;
            const u32* VisualClusters;
            u32 Count;
            u32 RangeStart;
            u32 RangeEnd;

            const Text::ShapedCluster* At(u32 drawIndex) const
            {
                const u32 index = VisualClusters ? VisualClusters[drawIndex] : drawIndex;
                if (index >= Shaped->ClusterCount) return nullptr;
                const Text::ShapedCluster* cluster = &Shaped->Clusters[index];
                if (cluster->RunIndex >= Shaped->RunCount) return nullptr;
                if (VisualClusters) return cluster;
                const u32 end = min(Shaped->TextLength, cluster->TextStart + cluster->TextLength);
                return end <= RangeStart || cluster->TextStart >= RangeEnd ? nullptr : cluster;
            }
        };

        struct ClusterPaint
        {
            Color DefaultColor;
            u8 DefaultDecorations;
            Opt<Color> DefaultDecorationColor;
            f32 DefaultDecorationThickness;
            const Text::PaintSpan* Spans;
            u32 SpanCount;

            const Text::PaintSpan* At(u32 position) const
            {
                u32 lo = 0;
                u32 hi = SpanCount;
                while (lo < hi)
                {
                    const u32 mid = lo + (hi - lo) / 2;
                    const Text::PaintSpan& span = Spans[mid];
                    if (position < span.Start) hi = mid;
                    else if (position - span.Start >= span.Length) lo = mid + 1;
                    else return &span;
                }
                return nullptr;
            }
            struct DecorationStyle
            {
                u8 Decorations = TextDecoration_None;
                Color Color = {};
                f32 Thickness = 0.0f;

                bool operator==(const DecorationStyle& other) const = default;
            };

            Color ColorAt(u32 position) const
            {
                const Text::PaintSpan* span = At(position);
                return span ? span->TextColor.Or(DefaultColor) : DefaultColor;
            }
            DecorationStyle DecorationAt(u32 position) const
            {
                const Text::PaintSpan* span = At(position);
                const u8 decorations = span ? span->Decorations.Or(DefaultDecorations) : DefaultDecorations;
                if (!HasDecoration(decorations)) return {};
                const Color color = (span && span->DecorationColor) ? span->DecorationColor.Value
                    : (DefaultDecorationColor ? DefaultDecorationColor.Value : (span ? span->TextColor.Or(DefaultColor) : DefaultColor));
                const f32 thickness = (span && span->DecorationThickness > 0.0f)
                    ? SanitizeDecorationThickness(span->DecorationThickness)
                    : DefaultDecorationThickness;
                return { decorations, color, thickness };
            }
            bool AnyDecoration() const
            {
                bool any = HasDecoration(DefaultDecorations);
                for (u32 i = 0; i < SpanCount && !any; i++) any = HasDecoration(Spans[i].Decorations.Or(DefaultDecorations));
                return any;
            }
        };

        void DrawDecorationLine(f32 x, f32 y, f32 width, f32 thickness, Color color)
        {
            if (width <= 0.0f || thickness <= 0.0f) return;

            const i32 left = (i32)floorf(x);
            const i32 right = (i32)ceilf(x + width);
            const i32 pixelThickness = max(1, (i32)lroundf(thickness));
            const i32 top = (i32)lroundf(y);
            const i32 bottom = top + pixelThickness;
            if (right <= left) return;

            FillRect({ left, top, right, bottom }, color);
        }

        void DrawDashedDecorationLine(f32 x, f32 y, f32 width, f32 thickness, Color color)
        {
            if (width <= 0.0f || thickness <= 0.0f) return;
            const f32 dash = max(ToPhysical(3.0f, g_frameState->DpiScale), thickness * 3.0f);
            const f32 gap = max(ToPhysical(2.0f, g_frameState->DpiScale), thickness * 2.0f);
            const f32 step = dash + gap;
            const f32 endX = x + width;
            for (f32 cx = x; cx < endX; cx += step)
            {
                DrawDecorationLine(cx, y, min(dash, endX - cx), thickness, color);
            }
        }

        void DrawWavyDecorationLine(f32 x, f32 y, f32 width, f32 thickness, Color color)
        {
            if (width <= 0.0f || thickness <= 0.0f) return;
            const f32 halfWave = max(ToPhysical(2.0f, g_frameState->DpiScale), thickness * 2.0f);
            const f32 amplitude = max(ToPhysical(1.1f, g_frameState->DpiScale), thickness * 1.1f);
            const f32 centerY = y + amplitude;

            const SArenaTemp scratch = SArena_BeginScratch();
            PathBuilder builder(scratch.Arena, 32);
            builder.MoveTo(x, centerY);
            f32 cx = x;
            f32 dir = -1.0f;
            const f32 endX = x + width;
            while (cx < endX)
            {
                const f32 nextX = min(cx + halfWave, endX);
                const f32 frac = (nextX - cx) / halfWave;
                const f32 ctrlX = cx + (nextX - cx) * 0.5f;
                const f32 ctrlY = centerY + dir * amplitude * frac;
                builder.QuadraticTo(ctrlX, ctrlY, nextX, centerY);
                cx = nextX;
                dir = -dir;
            }
            PathStyle style = {};
            style.Stroke(color, thickness).Join(PathStrokeJoin::Round).Cap(PathStrokeCap::Round);
            DrawPath(builder.View(), style);
            SArena_EndScratch(scratch);
        }

        void DrawRunDecorations(f32 originX, f32 baselineY, f32 drawWidth, Color color, const FontMetrics& metrics, u8 decorations,
            f32 thicknessOverride)
        {
            if (!HasDecoration(decorations) || drawWidth <= 0.0f || color.A == 0) return;

            const f32 underlineThickness = thicknessOverride > 0.0f ? thicknessOverride : metrics.UnderlineThickness;
            const f32 strikeThickness = thicknessOverride > 0.0f ? thicknessOverride : metrics.StrikethroughThickness;
            const f32 lineTop = baselineY - metrics.Ascent;
            const f32 lineBottom = baselineY + metrics.Descent + metrics.Leading;
            const auto clampTop = [&](f32 y, f32 height) -> f32
            {
                if (y + height > lineBottom) y = max(lineTop, lineBottom - height);
                return y;
            };

            if (decorations & TextDecoration_DoubleUnderline)
            {
                const f32 y = clampTop(baselineY + metrics.UnderlineOffset, underlineThickness * 3.0f);
                DrawDecorationLine(originX, y, drawWidth, underlineThickness, color);
                DrawDecorationLine(originX, y + underlineThickness * 2.0f, drawWidth, underlineThickness, color);
            }
            else if (decorations & TextDecoration_WavyUnderline)
            {
                DrawWavyDecorationLine(originX, baselineY + metrics.UnderlineOffset, drawWidth, underlineThickness, color);
            }
            else if (decorations & TextDecoration_DashedUnderline)
            {
                DrawDashedDecorationLine(originX, clampTop(baselineY + metrics.UnderlineOffset, underlineThickness), drawWidth,
                    underlineThickness, color);
            }
            else if (decorations & TextDecoration_Underline)
            {
                DrawDecorationLine(originX, clampTop(baselineY + metrics.UnderlineOffset, underlineThickness), drawWidth,
                    underlineThickness, color);
            }

            if (decorations & TextDecoration_Strikethrough)
            {
                const f32 strikeY = baselineY + metrics.StrikethroughOffset
                    + (metrics.StrikethroughThickness - strikeThickness) * 0.5f;
                DrawDecorationLine(originX, strikeY, drawWidth, strikeThickness, color);
            }
        }

        void DrawDecorations(const Text::ShapedText& shaped, const ClusterFilter& filter, const ClipEntry& clip, f32 originX,
            f32 baselineY, const ClusterPaint& paint)
        {
            if (!paint.AnyDecoration()) return;
            const Text::ShapedRun* runs = shaped.Runs;

            for (u32 drawIndex = 0; drawIndex < filter.Count;)
            {
                const Text::ShapedCluster* first = filter.At(drawIndex);
                const ClusterPaint::DecorationStyle deco = first ? paint.DecorationAt(first->TextStart) : ClusterPaint::DecorationStyle{};
                if (!HasDecoration(deco.Decorations) || deco.Color.A == 0)
                {
                    drawIndex++;
                    continue;
                }

                f32 start = first->X;
                f32 end = first->X + first->Advance;
                u32 next = drawIndex + 1;
                for (; next < filter.Count; next++)
                {
                    const Text::ShapedCluster* cluster = filter.At(next);
                    if (!cluster) continue;
                    if (cluster->RunIndex != first->RunIndex || paint.DecorationAt(cluster->TextStart) != deco
                        || cluster->X > end + 0.5f || cluster->X + cluster->Advance < start - 0.5f) break;
                    start = min(start, cluster->X);
                    end = max(end, cluster->X + cluster->Advance);
                }

                const f32 thickness = ToPhysical(deco.Thickness, g_frameState->DpiScale);
                const f32 pad = max(thickness, 2.0f);
                if (HorizontalRangeIntersectsClip(clip, originX + start - pad, originX + end + pad))
                {
                    const Text::ShapedRun& run = runs[first->RunIndex];
                    DrawRunDecorations(originX + start, baselineY, end - start, deco.Color, run.Metrics, deco.Decorations, thickness);
                }
                drawIndex = next;
            }
        }

        u32 FitPrefixRange(const Text::ShapedText& shaped, u32 start, u32 end, f32 budget)
        {
            start = min(start, shaped.TextLength);
            end = min(shaped.TextLength, end);
            if (start >= end || budget < 0.0f) return 0;

            u32 position = start;
            f32 width = 0.0f;
            const u32 first = LogicalClusterLowerBound(shaped, start);
            for (u32 logicalIndex = first; logicalIndex < shaped.ClusterCount && position < end; logicalIndex++)
            {
                const u32 clusterIndex = shaped.LogicalClusters ? shaped.LogicalClusters[logicalIndex] : logicalIndex;
                if (clusterIndex >= shaped.ClusterCount) continue;
                const Text::ShapedCluster& cluster = shaped.Clusters[clusterIndex];
                if (cluster.TextStart >= end) break;
                const u32 clusterEnd = min(end, cluster.TextStart + cluster.TextLength);
                if (clusterEnd <= position) continue;
                if (cluster.TextStart > position) break;
                if (width + cluster.Advance > budget) break;
                width += cluster.Advance;
                position = clusterEnd;
            }
            return position - start;
        }

        struct InlineFaces
        {
            FontMetrics Content;
            FontMetrics Strut;
            u16 Size;
        };

        FontMetrics StrutMetrics(u16 fontSize) { return MeasureFontMetrics({ .Size = fontSize }); }

        InlineFaces ResolveInlineFaces(FontSpec font)
        {
            InlineFaces faces = {};
            faces.Size = Text::ResolveSize(font.Size);
            font.Size = faces.Size;
            faces.Content = MeasureFontMetrics(font);

            const bool isStrutFace = !font.Family
                                     && font.ResolvedWeight() == (u16)FontWeight::Regular && !font.IsItalic();
            faces.Strut = isStrutFace ? faces.Content : StrutMetrics(faces.Size);
            return faces;
        }

        InlineMetrics InlineTextBox(Physical::Size natural, const InlineFaces& faces)
        {
            return ResolveTextBox(natural, faces.Content, faces.Strut);
        }

        f32 ImageIconAspect(Image::Handle image)
        {
            const auto info = Image::GetInfo(image);
            if (!info.Height) return 0.0f;
            return (f32)info.Width / (f32)info.Height;
        }

        void DrawImageIcon(Image::Handle image, Physical::Rect rect, Color color, u16 size, u8 hAlign, u8 vAlign)
        {
            if (rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;
            const f32 aspect = ImageIconAspect(image);
            if (!aspect) return;

            const f32 boxHeight = (f32)(rect.Bottom - rect.Top);
            const f32 height = min(ToPhysical((f32)size, g_frameState->DpiScale), min(boxHeight, (f32)(rect.Right - rect.Left) / aspect));
            const f32 width = height * aspect;
            const f32 left = ResolveOriginX(rect, width, hAlign);
            f32 top = (f32)rect.Top + (boxHeight - height) / 2.0f;
            if (vAlign != 1)
            {
                const f32 lineHeight = min(boxHeight, max(height, StrutMetrics(size).LineHeight));
                const f32 inset = (lineHeight - height) / 2.0f;
                top = vAlign == 0 ? (f32)rect.Top + inset : (f32)rect.Bottom - height - inset;
            }
            DrawImage(image, { left, top, left + width, top + height }, { .Tint = Color(255, 255, 255, color.A) });
        }

        bool ShapeGlyphIcon(const Icons::Glyph& glyph, u16 size, SArena* arena, SChar characters[2],
            Text::ShapedText* shaped)
        {
            if (!glyph.Family || !glyph.Codepoint || glyph.Codepoint > 0x10FFFF
                || (glyph.Codepoint >= 0xD800 && glyph.Codepoint <= 0xDFFF)) return false;
            const u32 characterCount = SChar_EncodeUtf16(glyph.Codepoint, characters);
            const Text::ShapeRequest request = { characters, characterCount, { glyph.Family, size, FontStyle_None }, nullptr, 0 };
            return Text::Shape(request, arena, shaped);
        }
    }

    namespace Text
    {
        u16 ResolveSize(u16 fontSize)
        {
            if (fontSize > 0) return fontSize;
            u16 configured = g_frameState->DefaultFontSize;
            return configured > 0 ? configured : c_fallbackFontSize;
        }

        FontSpec ResolveFont(const FontSpec& font)
        {
            return {
                font.Family ? font.Family : g_frameState->DefaultFontFamily,
                ResolveSize(font.Size),
                font.IsItalic() ? FontStyle_Italic : FontStyle_None,
                (FontWeight)font.ResolvedWeight(),
                font.ResolvedFeatures(),
                font.ResolvedTabSpaces(),
                font.ResolvedLetterSpacing(),
            };
        }

        FontSpec ResolveSpanFont(const FontSpec& base, const FontSpec& span)
        {
            FontWeight weight = SanitizeFontWeight(span.Weight);
            if (weight == FontWeight::Default)
            {
                weight = (span.Style & FontStyle_Bold) ? FontWeight::Bold : (FontWeight)base.ResolvedWeight();
            }
            return {
                span.Family ? span.Family : base.Family,
                span.Size > 0 ? span.Size : base.Size,
                span.IsItalic() ? FontStyle_Italic : FontStyle_None,
                weight,
                span.ResolvedFeatures(),
                span.TabSpaces != 0 ? span.ResolvedTabSpaces() : base.ResolvedTabSpaces(),
                span.ResolvedLetterSpacing(),
            };
        }

        u16 SaturateDimension(f32 value)
        {
            if (value <= 0.0f) return 0;
            return (u16)min(65535u, (u32)ceilf(value));
        }

        bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText, ShapeCacheMode mode)
        {
            if (!outText) return false;
            *outText = {};
            if (!arena || !request.Text || request.Length == 0) return true;
            Perf::CountText(Perf::Counter::TextRequests);

            if (g_shapeCache.Scale != g_frameState->DpiScale)
            {
                ResetShapeCache();
                g_shapeCache.Scale = g_frameState->DpiScale;
            }
            if (mode == ShapeCacheMode::Shared && g_shapeCache.ResetPending && g_shapeCache.FilledFrame != CurrentFrame())
            {
                Perf::Count(Perf::Counter::TextCacheResets);
                ResetShapeCache();
            }

            ShapeRequest normalized = request;
            normalized.Font = ResolveFont(request.Font);
            if (!normalized.Spans) normalized.SpanCount = 0;

            const u64 hash = ShapeRequestHash(normalized);
            const u32 cachedIndex = g_shapeCache.Index.Find(hash, [&](u32 entryIndex)
            {
                return ShapeRequestMatches(g_shapeCache.Entries[entryIndex].Key, normalized, hash);
            });
            if (cachedIndex != UINT32_MAX)
            {
                BorrowShape(g_shapeCache.Entries[cachedIndex], outText);
                return true;
            }

            if (mode == ShapeCacheMode::LookupOnly) return ShapeUncached(normalized, arena, outText);

            constexpr size_t perUnit =
                sizeof(ShapedGlyph) + sizeof(ShapedCluster) + sizeof(u32) + sizeof(ShapedRun) + sizeof(f32) + sizeof(SChar);
            if (normalized.Length > (c_shapeCacheBudget - 4096) / perUnit) return ShapeUncached(normalized, arena, outText);
            const size_t estimatedBytes = (size_t)normalized.Length * perUnit + (size_t)normalized.SpanCount * sizeof(StyleSpan) + 4096;

            if (!g_shapeCache.Arena)
                g_shapeCache.Arena = SArena_Create({ .Name = "shape cache", .Reserve = 64ull << 20, .Trim = SArenaTrim::Decommit });
            if (g_shapeCache.Count == c_shapeCacheCapacity || g_shapeCache.Arena->Used + estimatedBytes > c_shapeCacheBudget)
            {
                if (!g_shapeCache.ResetPending)
                {
                    g_shapeCache.ResetPending = true;
                    g_shapeCache.FilledFrame = CurrentFrame();
                }
                return ShapeUncached(normalized, arena, outText);
            }

            const SArenaTemp cacheStart = SArena_BeginTemp(g_shapeCache.Arena);
            ShapedText shaped = {};
            if (!ShapeUncached(normalized, g_shapeCache.Arena, &shaped))
            {
                SArena_EndTemp(cacheStart);
                return false;
            }

            const u32 entryIndex = g_shapeCache.Count;
            CachedShape& cached = g_shapeCache.Entries[entryIndex];
            if (!StoreShapeCacheKey(g_shapeCache.Arena, c_shapeCacheBudget, normalized, hash, &cached.Key))
            {
                CopyShape(shaped, arena, outText);
                Backend::ReleaseOwner(shaped.BackendOwner);
                SArena_EndTemp(cacheStart);
                return true;
            }

            g_shapeCache.Count++;
            cached.Shaped = shaped;
            S_FAIL_IF(!g_shapeCache.Index.Insert(hash, entryIndex));
            BorrowShape(cached, outText);
            return true;
        }

        bool MeasureTransientWidth(const ShapeRequest& request, f32& width)
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            ShapedText view = {};
            const bool ok = Shape(request, scratch.Arena, &view, ShapeCacheMode::LookupOnly);
            if (ok) width = view.Width;
            Release(&view);
            SArena_EndScratch(scratch);
            return ok;
        }

        bool ShapeOwned(const ShapeRequest& request, SArena* arena, ShapedText* outText, ShapeCacheMode mode)
        {
            ShapedText view = {};
            if (!Shape(request, arena, &view, mode))
            {
                if (outText) *outText = {};
                return false;
            }
            if (view.OwnsBackendOwner) *outText = view;
            else CopyShape(view, arena, outText);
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
            ResetShapeCache();
            SArena_Release(g_shapeCache.Arena);
            g_shapeCache.Arena = nullptr;
        }

        void OnFontsChanged()
        {
            ClearCache();
            GlyphAtlas::InvalidateMetrics();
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

        void AllocateShapeStorage(SArena* arena, u32 glyphCount, u32 clusterCount, u32 runCount, u32 textLength, bool allocateCaretOffsets,
            ShapedText* shaped)
        {
            shaped->Glyphs = glyphCount ? SArena_PushArrayRaw<ShapedGlyph>(arena, glyphCount) : nullptr;
            shaped->Clusters = clusterCount ? SArena_PushArrayRaw<ShapedCluster>(arena, clusterCount) : nullptr;
            shaped->LogicalClusters = clusterCount ? SArena_PushArrayRaw<u32>(arena, clusterCount) : nullptr;
            shaped->Runs = runCount ? SArena_PushArrayRaw<ShapedRun>(arena, runCount) : nullptr;
            shaped->CaretOffsets = allocateCaretOffsets ? SArena_PushArrayRaw<f32>(arena, (size_t)textLength + 1) : nullptr;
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

        void Draw(ShapedText* shaped, const SChar* characters, f32 originX, f32 baselineY, Color color, u8 decorations,
            const PaintSpan* paints, u32 paintCount, u32 rangeStart, u32 rangeLength, const u32* visualClusters, u32 visualClusterCount,
            Opt<Color> decorationColor, f32 decorationThickness)
        {
            if (!shaped || !g_frameState) return;
            const ClipEntry clip = DrawListCurrentClip();
            if (clip.ScissorRect.Right <= clip.ScissorRect.Left || clip.ScissorRect.Bottom <= clip.ScissorRect.Top) return;

            const bool translationOnly = IsTranslationOnly(g_frameState->CurrentTransform);
            if (translationOnly)
            {
                f32 maxAscent = shaped->PrimaryMetrics.Ascent;
                f32 maxDescent = shaped->PrimaryMetrics.Descent;
                f32 maxLineHeight = shaped->PrimaryMetrics.LineHeight;
                for (u32 i = 0; i < shaped->RunCount; i++)
                {
                    const FontMetrics& m = shaped->Runs[i].Metrics;
                    maxAscent = max(maxAscent, m.Ascent);
                    maxDescent = max(maxDescent, m.Descent);
                    maxLineHeight = max(maxLineHeight, m.LineHeight);
                }
                const f32 verticalMargin = max(maxLineHeight, 16.0f);
                if (!VerticalRangeIntersectsClip(clip, baselineY - maxAscent - verticalMargin,
                        baselineY + maxDescent + verticalMargin))
                {
                    return;
                }
            }

            BindGlyphRecords(shaped);
            rangeStart = min(rangeStart, shaped->TextLength);
            const ClusterFilter filter = {
                shaped,
                visualClusters,
                visualClusters ? visualClusterCount : shaped->ClusterCount,
                rangeStart,
                rangeStart + min(rangeLength, shaped->TextLength - rangeStart),
            };

            GlyphPlacer placer = { .TranslationOnly = translationOnly,
                .Antialiasing = DrawListTextAntialiasing(translationOnly, clip.ScissorRect) };
            DrawListReserveGlyphs(shaped->GlyphCount);

            const ShapedRun* runs = shaped->Runs;
            const ShapedGlyph* glyphs = shaped->Glyphs;
            const ClusterPaint paint = {
                color,
                SanitizeDecorations(decorations),
                decorationColor,
                SanitizeDecorationThickness(decorationThickness),
                paints,
                paints ? paintCount : 0,
            };
            u32 runIndex = UINT32_MAX;
            bool runVerticallyInside = false;
            Color clusterColor = color;
            u32 packedColor = PackGlyphColor(color, g_frameState->CurrentOpacity);
            u16 physicalSize64 = 0;
            for (u32 drawIndex = 0; drawIndex < filter.Count; drawIndex++)
            {
                const ShapedCluster* cluster = filter.At(drawIndex);
                if (!cluster) continue;
                const ShapedRun& run = runs[cluster->RunIndex];
                if (runIndex != cluster->RunIndex)
                {
                    placer.FinishRun();
                    runIndex = cluster->RunIndex;
                    physicalSize64 = Backend::PhysicalSize64(run);
                    const f32 pad = max(run.Metrics.LineHeight * 0.5f, 4.0f);
                    runVerticallyInside = VerticalRangeInsideClip(clip, baselineY - run.Metrics.Ascent - pad,
                        baselineY + run.Metrics.Descent + pad);
                }
                if (paint.SpanCount)
                {
                    const Color resolved = paint.ColorAt(cluster->TextStart);
                    if (resolved != clusterColor)
                    {
                        clusterColor = resolved;
                        packedColor = PackGlyphColor(clusterColor, g_frameState->CurrentOpacity);
                    }
                }
                if (clusterColor.A == 0) continue;
                const bool cpuCull = !runVerticallyInside
                    || !HorizontalRangeInsideClip(clip, originX + cluster->X, originX + cluster->X + cluster->Advance);

                if (cluster->IsColor && characters && cluster->TextLength > 0 && cluster->TextStart + cluster->TextLength <= shaped->TextLength)
                {
                    const GlyphAtlas::Placement placement = placer.Resolve(originX + cluster->X, baselineY);
                    const GlyphAtlas::Entry* entry = GlyphAtlas::AcquireCluster(run.FontId, run.FontHandle, characters + cluster->TextStart,
                        cluster->TextLength, physicalSize64, placement);
                    if (entry) placer.Push(entry, placement, packedColor, cpuCull);
                    continue;
                }

                const u32 glyphEnd = min(shaped->GlyphCount, cluster->GlyphStart + cluster->GlyphCount);
                for (u32 glyphIndex = cluster->GlyphStart; glyphIndex < glyphEnd; glyphIndex++)
                {
                    const ShapedGlyph& glyph = glyphs[glyphIndex];
                    const bool ownRun = glyph.RunIndex == cluster->RunIndex || glyph.RunIndex >= shaped->RunCount;
                    const ShapedRun& glyphRun = ownRun ? run : runs[glyph.RunIndex];
                    const GlyphAtlas::Placement placement = placer.Resolve(originX + glyph.X, baselineY + glyph.Y);
                    const GlyphAtlas::Entry* entry = glyph.RecordId != GlyphAtlas::InvalidGlyphRecord
                        ? GlyphAtlas::AcquireGlyph(glyph.RecordId, glyphRun.FontHandle, placement)
                        : GlyphAtlas::AcquireGlyph(glyphRun.FontId, glyphRun.FontHandle, glyph.GlyphIndex,
                            ownRun ? physicalSize64 : Backend::PhysicalSize64(glyphRun), placement);
                    if (entry) placer.Push(entry, placement, packedColor, cpuCull || !ownRun);
                }
            }

            placer.FinishRun();
            DrawDecorations(*shaped, filter, clip, originX, baselineY, paint);
        }

        void DrawShaped(ShapedText* shaped, const SChar* characters, u32 start, u32 length, Physical::Rect rect, Color color, u8 decorations,
            const PaintSpan* paints, u32 paintCount, TextAlign align, TextOverflow overflow, const u32* visualClusters = nullptr,
            u32 visualClusterCount = 0, Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f)
        {
            if (!shaped || !g_frameState || shaped->TextLength == 0) return;
            start = min(start, shaped->TextLength);
            length = min(length, shaped->TextLength - start);
            if (length == 0 || !HasVisiblePaint(color, decorations, decorationColor, paintCount)) return;

            f32 left = 0.0f;
            f32 right = shaped->Width;
            if (start != 0 || length != shaped->TextLength) RangeBounds(*shaped, start, length, &left, &right);
            const f32 width = right - left;

            u8 horizontal = 0;
            u8 vertical = 0;
            DecomposeTextAlign(align, horizontal, vertical);
            const f32 originX = ResolveOriginX(rect, width, horizontal) - left;
            const f32 baselineY = ResolveBaselineY(rect, shaped->PrimaryMetrics, vertical);
            const bool clip = overflow != TextOverflow::Visible
                && (width > (f32)(rect.Right - rect.Left) || shaped->PrimaryMetrics.LineHeight > (f32)(rect.Bottom - rect.Top));
            if (clip) PushClipRect(rect);
            Draw(shaped, characters, originX, baselineY, color, decorations, paints, paintCount, start, length, visualClusters,
                visualClusterCount, decorationColor, decorationThickness);
            if (clip) PopClipRect();
        }

        void DrawRange(ShapedText* shaped, const SChar* characters, u32 start, u32 length, Physical::Rect rect, Color color, TextAlign align,
            TextOverflow overflow, const u32* visualClusters, u32 visualClusterCount, u8 decorations, const PaintSpan* paints, u32 paintCount,
            Opt<Color> decorationColor, f32 decorationThickness)
        {
            DrawShaped(shaped, characters, start, length, rect, color, decorations, paints, paintCount, align, overflow, visualClusters,
                visualClusterCount, decorationColor, decorationThickness);
        }
    }

    namespace
    {
        void DrawEllipsized(Text::ShapedText* shaped, const SChar* characters, Physical::Rect rect, Color color, u8 decorations,
            const Text::PaintSpan* paints, u32 paintCount, const Text::ShapeRequest& request, TextAlign align,
            Opt<Color> decorationColor, f32 decorationThickness)
        {
            const f32 available = (f32)(rect.Right - rect.Left);
            if (available <= 0.0f) return;
            if (shaped->Width <= available)
            {
                Text::DrawShaped(shaped, characters, 0, shaped->TextLength, rect, color, decorations, paints, paintCount, align,
                    TextOverflow::Hidden, nullptr, 0, decorationColor, decorationThickness);
                return;
            }

            const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);
            Text::ShapeRequest markerRequest = request;
            markerRequest.Text = &c_ellipsis;
            markerRequest.Length = 1;
            markerRequest.Spans = nullptr;
            markerRequest.SpanCount = 0;
            Text::ShapedText marker = {};
            if (!Text::Shape(markerRequest, temp.Arena, &marker))
            {
                SArena_EndTemp(temp);
                return;
            }

            const f32 budget = available - marker.Width;
            if (budget >= 0.0f)
            {
                const u32 prefix = FitPrefixRange(*shaped, 0, shaped->TextLength, budget);
                f32 prefixLeft = 0.0f;
                f32 prefixRight = 0.0f;
                if (prefix) Text::RangeBounds(*shaped, 0, prefix, &prefixLeft, &prefixRight);
                const f32 prefixWidth = prefixRight - prefixLeft;
                const u32 logical = LogicalClusterLowerBound(*shaped, 0);
                const u32 first = shaped->LogicalClusters && logical < shaped->ClusterCount ? shaped->LogicalClusters[logical] : logical;
                const bool rtl = first < shaped->ClusterCount && (shaped->Clusters[first].BidiLevel & 1);

                u8 horizontal = 0;
                u8 vertical = 0;
                DecomposeTextAlign(align, horizontal, vertical);
                const f32 originX = ResolveOriginX(rect, prefixWidth + marker.Width, horizontal);
                const f32 baselineY = ResolveBaselineY(rect, shaped->PrimaryMetrics, vertical);
                const f32 prefixX = rtl ? originX + marker.Width : originX;
                const f32 markerX = rtl ? originX : originX + prefixWidth;
                const ClusterPaint paint = {
                    color,
                    Text::SanitizeDecorations(decorations),
                    decorationColor,
                    SanitizeDecorationThickness(decorationThickness),
                    paints,
                    paintCount,
                };
                const u32 last = prefix ? prefix - 1 : 0;
                const ClusterPaint::DecorationStyle markerDeco = paint.DecorationAt(last);
                PushClipRect(rect);
                if (prefix)
                {
                    Text::Draw(shaped, characters, prefixX - prefixLeft, baselineY, color, decorations, paints, paintCount, 0, prefix,
                        nullptr, 0, decorationColor, decorationThickness);
                }
                Text::Draw(&marker, &c_ellipsis, markerX, baselineY, paint.ColorAt(last), markerDeco.Decorations, nullptr, 0, 0,
                    UINT32_MAX, nullptr, 0, HasDecoration(markerDeco.Decorations) ? Opt<Color>(markerDeco.Color) : Opt<Color>{},
                    markerDeco.Thickness);
                PopClipRect();
            }
            Text::Release(&marker);
            SArena_EndTemp(temp);
        }
    }

    void DrawString(SString text, Physical::Rect rect, Color color, FontSpec font, TextAlign align, TextOverflow overflow, u8 decorations,
        Opt<Color> decorationColor, f32 decorationThickness)
    {
        DrawString(text, rect, color, nullptr, 0, font, align, overflow, decorations, decorationColor, decorationThickness);
    }

    void DrawString(SString text, Physical::Rect rect, Color defaultColor, const TextSpan* spans, u32 spanCount, FontSpec font,
        TextAlign align, TextOverflow overflow, u8 decorations, Opt<Color> decorationColor, f32 decorationThickness)
    {
        if (!text.Data || text.Data->Length == 0 || !g_frameState) return;
        const u32 length = min(text.Data->Length, c_maxDrawnTextLength);
        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);

        const FontSpec resolvedBase = Text::ResolveFont(font);
        Text::StyleSpan* styles = spans && spanCount ? SArena_PushArray<Text::StyleSpan>(temp.Arena, spanCount) : nullptr;
        Text::PaintSpan* paints = spans && spanCount ? SArena_PushArray<Text::PaintSpan>(temp.Arena, spanCount) : nullptr;
        u32 styleCount = 0;
        u32 paintCount = 0;
        u32 cursor = 0;
        for (u32 i = 0; styles && i < spanCount; i++)
        {
            const TextSpan& span = spans[i];
            const u32 start = max(cursor, span.Start);
            if (start >= length) break;
            const u64 rawEnd = (u64)span.Start + span.Length;
            const u32 end = rawEnd > length ? length : (u32)rawEnd;
            if (start >= end) continue;
            cursor = end;
            FontWeight spanWeight = span.FontWeight.Or(FontWeight::Default);
            u8 spanStyle = resolvedBase.Style;
            if (span.FontStyle)
            {
                if (*span.FontStyle == FontStyle_None)
                {
                    spanStyle = FontStyle_None;
                    if (spanWeight == FontWeight::Default) spanWeight = FontWeight::Regular;
                }
                else
                {
                    if (*span.FontStyle & FontStyle_Italic) spanStyle = FontStyle_Italic;
                    if (spanWeight == FontWeight::Default && (*span.FontStyle & FontStyle_Bold)) spanWeight = FontWeight::Bold;
                }
            }
            const FontSpec spanSpec = {
                span.FontFamily,
                span.FontSize,
                spanStyle,
                spanWeight,
                resolvedBase.Features,
                resolvedBase.TabSpaces,
                resolvedBase.LetterSpacing,
            };
            const FontSpec resolvedSpan = Text::ResolveSpanFont(resolvedBase, spanSpec);
            if (resolvedSpan != resolvedBase)
            {
                FontSpec styleFont = resolvedSpan;
                styleFont.Family = span.FontFamily;
                styleFont.Size = span.FontSize;
                styles[styleCount++] = { start, end - start, styleFont };
            }
            const f32 spanThickness = SanitizeDecorationThickness(span.DecorationThickness);
            if (span.TextColor || span.Decorations || span.DecorationColor || spanThickness > 0.0f)
            {
                const Opt<u8> spanDecorations = span.Decorations ? Opt<u8>(Text::SanitizeDecorations(*span.Decorations)) : Opt<u8>{};
                paints[paintCount++] = { start, end - start, span.TextColor, spanDecorations, span.DecorationColor, spanThickness };
            }
        }
        if (!Text::HasVisiblePaint(defaultColor, decorations, decorationColor, paintCount))
        {
            SArena_EndTemp(temp);
            return;
        }

        const Text::ShapeRequest request = { text.Data->Base, length, font, styles, styleCount };
        Text::ShapedText shaped = {};
        if (!Text::Shape(request, temp.Arena, &shaped))
        {
            SArena_EndTemp(temp);
            return;
        }
        if (overflow == TextOverflow::Ellipsis)
        {
            DrawEllipsized(&shaped, text.Data->Base, rect, defaultColor, decorations, paints, paintCount, request, align, decorationColor,
                decorationThickness);
        }
        else
        {
            Text::DrawShaped(&shaped, text.Data->Base, 0, length, rect, defaultColor, decorations, paints, paintCount, align, overflow,
                nullptr, 0, decorationColor, decorationThickness);
        }
        Text::Release(&shaped);
        SArena_EndTemp(temp);
    }

    FontMetrics MeasureFontMetrics(FontSpec font)
    {
        return g_frameState ? ScaleMetrics(Text::Backend::MeasureFont(font), g_frameState->DpiScale) : FontMetrics{};
    }

    Physical::Size MeasureString(const SChar* characters, u32 length, FontSpec font)
    {
        if (!characters || length == 0 || !g_frameState) return {};
        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);
        const Text::ShapeRequest request = { characters, min(length, c_maxDrawnTextLength), font, nullptr, 0 };
        Text::ShapedText shaped = {};
        Physical::Size result = {};
        if (Text::Shape(request, temp.Arena, &shaped))
        {
            result = { Text::SaturateDimension(shaped.Width), Text::SaturateDimension(shaped.PrimaryMetrics.LineHeight) };
            Text::Release(&shaped);
        }
        SArena_EndTemp(temp);
        return result;
    }

    Physical::Size MeasureString(SString text, FontSpec font)
    {
        if (!text.Data || text.Data->Length == 0) return {};
        return MeasureString(text.Data->Base, text.Data->Length, font);
    }

    void DrawIcon(Icons::Icon icon, Physical::Rect rect, Color color, u16 fontSize, TextAlign align)
    {
        if (color.A == 0 || !g_frameState) return;

        const Icons::Symbol symbol = Icons::Resolve(icon);
        if (symbol.Kind == Icons::SymbolKind::None) return;

        const u16 size = Text::ResolveSize(fontSize);
        u8 hAlign = 0;
        u8 vAlign = 0;
        DecomposeTextAlign(align, hAlign, vAlign);

        if (symbol.Kind == Icons::SymbolKind::Image)
        {
            DrawImageIcon(symbol.Bitmap, rect, color, size, hAlign, vAlign);
            return;
        }
        if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
        {
            Text::Backend::DrawSystemSymbol(symbol.SystemName, rect, color, size, hAlign, vAlign);
            return;
        }
        if (symbol.Kind != Icons::SymbolKind::GlyphInFamily) return;

        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);
        SChar characters[2] = {};
        Text::ShapedText shaped = {};
        if (!ShapeGlyphIcon(symbol.Glyph, size, temp.Arena, characters, &shaped))
        {
            SArena_EndTemp(temp);
            return;
        }

        f32 originX = (f32)rect.Left;
        f32 baselineY = ResolveIconBaselineY(rect, shaped.PrimaryMetrics, vAlign);
        if (hAlign != 0 || vAlign != 0)
        {
            f32 inkLeft = 0.0f;
            f32 inkTop = 0.0f;
            f32 inkRight = 0.0f;
            f32 inkBottom = 0.0f;
            if (Text::Backend::ShapeInkBounds(shaped, &inkLeft, &inkTop, &inkRight, &inkBottom))
            {
                if (inkRight > inkLeft)
                {
                    if (hAlign == 1) originX = ((f32)rect.Left + (f32)rect.Right) * 0.5f - (inkLeft + inkRight) * 0.5f;
                    else if (hAlign == 2) originX = (f32)rect.Right - inkRight;
                }
                if (inkBottom > inkTop)
                {
                    if (vAlign == 1) baselineY = ((f32)rect.Top + (f32)rect.Bottom) * 0.5f - (inkTop + inkBottom) * 0.5f;
                    else if (vAlign == 2) baselineY = (f32)rect.Bottom - inkBottom;
                }
            }
            else if (hAlign == 1)
            {
                originX = ((f32)rect.Left + (f32)rect.Right) * 0.5f - shaped.Width * 0.5f;
            }
            else if (hAlign == 2)
            {
                originX = (f32)rect.Right - shaped.Width;
            }
        }

        Text::Draw(&shaped, characters, originX, baselineY, color);
        Text::Release(&shaped);
        SArena_EndTemp(temp);
    }

    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize)
    {
        if (!g_frameState) return {};

        const Icons::Symbol symbol = Icons::Resolve(icon);
        if (symbol.Kind == Icons::SymbolKind::None) return {};

        const u16 size = Text::ResolveSize(fontSize);
        const FontMetrics strut = StrutMetrics(size);

        if (symbol.Kind == Icons::SymbolKind::Image)
        {
            const f32 aspect = ImageIconAspect(symbol.Bitmap);
            if (!aspect) return {};
            return ResolveIconBox(Text::SaturateDimension(ToPhysical((f32)size, g_frameState->DpiScale) * aspect), strut, strut);
        }
        if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
        {
            Physical::Size natural = {};
            if (!Text::Backend::MeasureSystemSymbol(symbol.SystemName, size, &natural)) return {};
            return ResolveIconBox(natural.Width, strut, strut);
        }
        if (symbol.Kind != Icons::SymbolKind::GlyphInFamily) return {};

        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);
        SChar characters[2] = {};
        Text::ShapedText shaped = {};
        if (!ShapeGlyphIcon(symbol.Glyph, size, temp.Arena, characters, &shaped))
        {
            SArena_EndTemp(temp);
            return {};
        }

        const InlineMetrics result = ResolveIconBox(Text::SaturateDimension(shaped.Width), shaped.PrimaryMetrics, strut);
        Text::Release(&shaped);
        SArena_EndTemp(temp);
        return result;
    }

    InlineMetrics MeasureInlineText(SString string, FontSpec font)
    {
        const InlineFaces faces = ResolveInlineFaces(font);
        font.Size = faces.Size;
        const Physical::Size natural = string.Data ? MeasureString(string.Data->Base, string.Data->Length, font) : Physical::Size{};
        return InlineTextBox(natural, faces);
    }

    u16 MeasureInlineLineHeight(FontSpec font)
    {
        return MeasureInlineFaceMetrics(font).LineBox.Height;
    }

    InlineMetrics MeasureInlineFaceMetrics(FontSpec font)
    {
        const InlineFaces faces = ResolveInlineFaces(font);
        return InlineTextBox({ 0, Text::SaturateDimension(faces.Content.LineHeight) }, faces);
    }
}
