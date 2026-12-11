#include "loopui/pch.h"
#include "loopui/platform/renderer/internal/text.h"

#include "loopui/core/perf_internal.h"
#include "loopui/core/utils.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/text/text.h"

namespace Renderer
{
    u32 GetFontMetricsGeneration() { return GlyphAtlas::GetMetricsGeneration(); }

    namespace
    {
        constexpr u16 c_fallbackFontSize = 14;
        constexpr u32 c_maxDrawnTextLength = 4096;
        constexpr SChar c_ellipsis = u'\u2026';

        f32 ResolveOriginX(Rect32 rect, f32 drawWidth, u8 horizontal)
        {
            const f32 rectWidth = (f32)(rect.Right - rect.Left);
            if (horizontal == 1) return (f32)rect.Left + (rectWidth - drawWidth) / 2.0f;
            if (horizontal == 2) return (f32)rect.Left + rectWidth - drawWidth;
            return (f32)rect.Left;
        }

        f32 ResolveBaselineY(Rect32 rect, const FontMetrics& metrics, u8 vertical)
        {
            const f32 top = (f32)rect.Top;
            const f32 rectHeight = (f32)(rect.Bottom - rect.Top);

            if (vertical == 1)
            {
                const f32 internalLeading = metrics.Ascent - metrics.CapHeight;
                const f32 baselineCorrection = (internalLeading - metrics.Descent) / 2.0f;
                return top + (rectHeight - metrics.LineHeight) / 2.0f + metrics.Ascent - baselineCorrection;
            }
            if (vertical == 2)
            {
                return top + rectHeight - metrics.Descent - metrics.Leading;
            }
            return top + metrics.Ascent;
        }

        f32 ResolveIconBaselineY(Rect32 rect, const FontMetrics& metrics, u8 vertical)
        {
            if (vertical == 1)
            {
                return (f32)rect.Top + ((f32)(rect.Bottom - rect.Top) - metrics.LineHeight) / 2.0f + metrics.Ascent;
            }
            return ResolveBaselineY(rect, metrics, vertical);
        }

        bool HasDecoration(u16 styleFlags)
        {
            return (styleFlags & (TextStyle_Underline | TextStyle_DoubleUnderline | TextStyle_Strikethrough)) != 0;
        }

        InlineMetrics ResolveInlineBox(Size16 natural, const FontMetrics& contentFace, u16 lineHeight, bool isIcon)
        {
            InlineMetrics result = {};
            result.Natural = natural;
            result.LineBox = { natural.Width, lineHeight };

            const Rect32 box = { 0, 0, (i32)result.LineBox.Width, (i32)result.LineBox.Height };
            const f32 baseline = isIcon ? ResolveIconBaselineY(box, contentFace, 1) : ResolveBaselineY(box, contentFace, 1);
            result.Baseline = Text::SaturateDimension(baseline);
            return result;
        }

        InlineMetrics ResolveTextBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace)
        {
            return ResolveInlineBox(natural, contentFace, max(natural.Height, Text::SaturateDimension(strutFace.LineHeight)), false);
        }

        InlineMetrics ResolveIconBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace)
        {
            return ResolveInlineBox(natural, contentFace, Text::SaturateDimension(strutFace.LineHeight), true);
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

        struct ShapeCacheSpan
        {
            u32 Start;
            u32 Length;
            const SChar* FontFamily;
            u16 FontSize;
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

        const SChar* ResolveOptionalSpanFamily(const SChar* family)
        {
            return (family && family[0] != u'\0') ? Text::ResolveFamily(family) : nullptr;
        }

        u64 ShapeRequestHash(const Text::ShapeRequest& request, const SChar* family)
        {
            u64 hash = Hash64Bytes(request.Text, request.Length * sizeof(SChar));
            hash = Hash64Bytes(family, (u32)SStr_Length(family) * sizeof(SChar), hash);
            hash = Hash64Value((u64)request.FontSize | ((u64)request.StyleFlags << 16), hash);
            for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
            {
                const Text::StyleSpan& span = request.Spans[spanIndex];
                hash = Hash64Value((u64)span.Start | ((u64)span.Length << 32), hash);
                hash = Hash64Value((u64)span.StyleFlags | ((u64)span.FontSize << 16), hash);
                const SChar* spanFamily = ResolveOptionalSpanFamily(span.FontFamily);
                if (spanFamily) hash = Hash64Bytes(spanFamily, (u32)SStr_Length(spanFamily) * sizeof(SChar), hash);
                else hash = Hash64Value(0u, hash);
            }
            return hash;
        }

        bool ShapeRequestMatches(const ShapeCacheKey& cached, const Text::ShapeRequest& request, const SChar* family, u64 hash)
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
                const Text::StyleSpan& b = request.Spans[spanIndex];
                if (a.Start != b.Start || a.Length != b.Length || a.StyleFlags != b.StyleFlags || a.FontSize != b.FontSize)
                {
                    return false;
                }
                const SChar* bFamily = ResolveOptionalSpanFamily(b.FontFamily);
                if ((a.FontFamily != nullptr) != (bFamily != nullptr)) return false;
                if (a.FontFamily && SStr_Compare(a.FontFamily, bFamily) != 0) return false;
            }
            return true;
        }

        bool StoreShapeCacheKey(
            SArena* arena, size_t budget, const Text::ShapeRequest& request, const SChar* family, u64 hash, ShapeCacheKey* outKey)
        {
            const size_t familyLength = SStr_Length(family);
            size_t spanFamilyBytes = 0;
            for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
            {
                const SChar* spanFamily = ResolveOptionalSpanFamily(request.Spans[spanIndex].FontFamily);
                if (spanFamily) spanFamilyBytes += ((size_t)SStr_Length(spanFamily) + 1) * sizeof(SChar) + alignof(SChar);
            }
            const size_t bytes = ((size_t)request.Length + 1) * sizeof(SChar) + (familyLength + 1) * sizeof(SChar)
                                 + (size_t)request.SpanCount * sizeof(ShapeCacheSpan) + spanFamilyBytes
                                 + alignof(SChar) * 2 + alignof(ShapeCacheSpan);
            if (bytes > budget || arena->Used > budget - bytes) return false;

            SChar* text = SArena_PushArrayRaw<SChar>(arena, (size_t)request.Length + 1);
            memcpy(text, request.Text, (size_t)request.Length * sizeof(SChar));
            text[request.Length] = 0;

            SChar* familyCopy = SArena_PushArrayRaw<SChar>(arena, familyLength + 1);
            memcpy(familyCopy, family, familyLength * sizeof(SChar));
            familyCopy[familyLength] = 0;

            ShapeCacheSpan* spans = request.SpanCount ? SArena_PushArrayRaw<ShapeCacheSpan>(arena, request.SpanCount) : nullptr;
            for (u32 spanIndex = 0; spanIndex < request.SpanCount; spanIndex++)
            {
                const Text::StyleSpan& src = request.Spans[spanIndex];
                const SChar* resolvedSpanFamily = ResolveOptionalSpanFamily(src.FontFamily);
                SChar* spanFamilyCopy = nullptr;
                if (resolvedSpanFamily)
                {
                    const size_t len = SStr_Length(resolvedSpanFamily);
                    spanFamilyCopy = SArena_PushCopy<SChar>(arena, resolvedSpanFamily, len + 1);
                }
                spans[spanIndex] = { src.Start, src.Length, spanFamilyCopy, src.FontSize, src.StyleFlags };
            }

            *outKey = { hash, text, familyCopy, spans, request.Length, request.SpanCount, request.FontSize, request.StyleFlags };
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
            return Text::Backend::Shape(request, arena, outText);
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
            f32 Dpi = 1.0f;
            f32 CachedLogicalY = 0.0f;
            GlyphAtlas::Placement CachedY = {};

            GlyphAtlas::Placement Resolve(f32 logicalX, f32 logicalY)
            {
                const Matrix3x2& transform = g_frameState->CurrentTransform;
                if (!TranslationOnly)
                {
                    f32 x = 0.0f;
                    f32 y = 0.0f;
                    TransformPoint(logicalX, logicalY, transform, x, y);
                    return GlyphAtlas::ResolvePlacement(x * Dpi, y * Dpi);
                }
                if (!CachedYValid || CachedLogicalY != logicalY)
                {
                    CachedY = {};
                    GlyphAtlas::ResolvePlacementY((logicalY + transform.M32) * Dpi, &CachedY);
                    CachedLogicalY = logicalY;
                    CachedYValid = true;
                }
                GlyphAtlas::Placement placement = CachedY;
                GlyphAtlas::ResolvePlacementX((logicalX + transform.M31) * Dpi, &placement);
                return placement;
            }
        };

        void PushGlyph(const GlyphAtlas::Entry* entry, GlyphAtlas::Placement placement, u32 packedColor, u32 monochromeShading, bool cpuCull)
        {
            const u32 shading = entry->IsColor ? (u32)ShadingType::ColorGlyph : monochromeShading;
            DrawListPushGlyph(entry->PageHandle, (f32)(placement.BaselineX + entry->OffsetX), (f32)(placement.BaselineY + entry->OffsetY),
                entry->X, entry->Y, entry->Width, entry->Height, packedColor, shading, cpuCull);
        }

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
            u16 DefaultDecorations;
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
            Color ColorAt(u32 position) const
            {
                const Text::PaintSpan* span = At(position);
                return span ? span->TextColor.Or(DefaultColor) : DefaultColor;
            }
            Color DecorationColorAt(u32 position) const
            {
                const Text::PaintSpan* span = At(position);
                if (!span) return DefaultColor;
                return span->DecorationColor.Or(span->TextColor.Or(DefaultColor));
            }
            u16 DecorationsAt(u32 position) const
            {
                const Text::PaintSpan* span = At(position);
                return span ? span->Decorations.Or(DefaultDecorations) : DefaultDecorations;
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

            i32 left = (i32)floorf(x);
            i32 right = (i32)ceilf(x + width);
            i32 top = (i32)floorf(y);
            i32 bottom = (i32)ceilf(y + thickness);
            if (right <= left) return;
            if (bottom <= top) bottom = top + 1;

            FillRect({ left, top, right, bottom }, color);
        }

        void DrawRunDecorations(f32 originX, f32 baselineY, f32 drawWidth, Color color, const FontMetrics& metrics, u16 styleFlags)
        {
            if (!HasDecoration(styleFlags) || drawWidth <= 0.0f) return;

            if (styleFlags & TextStyle_DoubleUnderline)
            {
                const f32 thickness = metrics.UnderlineThickness;
                DrawDecorationLine(originX, baselineY + metrics.UnderlineOffset, drawWidth, thickness, color);
                DrawDecorationLine(originX, baselineY + metrics.UnderlineOffset + thickness * 2.0f, drawWidth, thickness, color);
            }
            else if (styleFlags & TextStyle_Underline)
            {
                DrawDecorationLine(originX, baselineY + metrics.UnderlineOffset, drawWidth, metrics.UnderlineThickness, color);
            }

            if (styleFlags & TextStyle_Strikethrough)
            {
                DrawDecorationLine(originX, baselineY + metrics.StrikethroughOffset, drawWidth, metrics.StrikethroughThickness, color);
            }
        }

        void DrawDecorations(const Text::ShapedText& shaped, const ClusterFilter& filter, f32 originX, f32 baselineY, const ClusterPaint& paint)
        {
            if (!paint.AnyDecoration()) return;
            const Text::ShapedRun* runs = shaped.Runs;

            for (u32 drawIndex = 0; drawIndex < filter.Count;)
            {
                const Text::ShapedCluster* first = filter.At(drawIndex);
                const u16 decorations = first ? paint.DecorationsAt(first->TextStart) : TextStyle_None;
                if (!HasDecoration(decorations))
                {
                    drawIndex++;
                    continue;
                }

                f32 start = first->X;
                f32 end = first->X + first->Advance;
                const Color color = paint.DecorationColorAt(first->TextStart);
                u32 next = drawIndex + 1;
                for (; next < filter.Count; next++)
                {
                    const Text::ShapedCluster* cluster = filter.At(next);
                    if (!cluster) continue;
                    if (cluster->RunIndex != first->RunIndex || paint.DecorationsAt(cluster->TextStart) != decorations
                        || paint.DecorationColorAt(cluster->TextStart) != color || cluster->X > end + 0.5f
                        || cluster->X + cluster->Advance < start - 0.5f) break;
                    start = min(start, cluster->X);
                    end = max(end, cluster->X + cluster->Advance);
                }

                const Text::ShapedRun& run = runs[first->RunIndex];
                DrawRunDecorations(originX + start, baselineY, end - start, color, run.Metrics, decorations);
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

        FontMetrics StrutMetrics(u16 fontSize) { return MeasureFontMetrics(nullptr, fontSize, TextStyle_None); }

        InlineFaces ResolveInlineFaces(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            InlineFaces faces = {};
            faces.Size = Text::ResolveSize(fontSize);
            faces.Content = MeasureFontMetrics(fontFamily, faces.Size, styleFlags);

            const bool isStrutFace = (fontFamily == nullptr || fontFamily[0] == u'\0') && styleFlags == TextStyle_None;
            faces.Strut = isStrutFace ? faces.Content : StrutMetrics(faces.Size);
            return faces;
        }

        InlineMetrics InlineTextBox(Size16 natural, const InlineFaces& faces)
        {
            return ResolveTextBox(natural, faces.Content, faces.Strut);
        }

        struct ImageIconBox
        {
            FontMetrics Strut = {};
            Size16 Natural = {};
        };

        bool ResolveImageIcon(Icons::Icon icon, u16 fontSize, ImageIconBox* out)
        {
            if (!Image::IsValid(icon.Bitmap)) return false;

            const u16 em = Text::ResolveSize(fontSize);
            out->Strut = StrutMetrics(em);

            Image::Info info = {};
            const bool measured = Image::GetInfo(icon.Bitmap, &info) && info.Width > 0 && info.Height > 0;
            const f32 aspect = measured ? (f32)info.Width / (f32)info.Height : 1.0f;

            out->Natural = { Text::SaturateDimension((f32)em * aspect), em };
            return true;
        }

        bool MeasureImageIcon(Icons::Icon icon, u16 fontSize, InlineMetrics* outMetrics)
        {
            ImageIconBox box = {};
            if (!outMetrics || !ResolveImageIcon(icon, fontSize, &box)) return false;

            *outMetrics = ResolveIconBox(box.Natural, box.Strut, box.Strut);
            return true;
        }

        bool DrawImageIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign align)
        {
            ImageIconBox box = {};
            if (!ResolveImageIcon(icon, fontSize, &box)) return false;
            if (color.A == 0) return true;

            u8 hAlign, vAlign;
            DecomposeTextAlign(align, hAlign, vAlign);

            const f32 width = (f32)box.Natural.Width;
            const f32 height = (f32)box.Natural.Height;
            const f32 lineTop = ResolveIconBaselineY(rect, box.Strut, vAlign) - box.Strut.Ascent;
            const f32 top = lineTop + (box.Strut.LineHeight - height) / 2.0f;
            const f32 left = ResolveOriginX(rect, width, hAlign);

            DrawImage(icon.Bitmap, { left, top, left + width, top + height }, Image::Sampling::Linear, Color(255, 255, 255, color.A));
            return true;
        }

        bool ShapeGlyphIcon(const Icons::FontGlyph& glyph, u16 size, SArena* arena, SChar characters[2], u32* characterCount,
            Text::ShapedText* shaped)
        {
            if (!glyph.Family || glyph.Codepoint == 0 || glyph.Codepoint > 0x10FFFF) return false;
            *characterCount = SChar_EncodeUtf16(glyph.Codepoint, characters);
            const Text::ShapeRequest request = { characters, *characterCount, glyph.Family, size, TextStyle_None, nullptr, 0 };
            return Text::Shape(request, arena, shaped);
        }
    }

    namespace Text
    {
        const SChar* ResolveFamily(const SChar* fontFamily)
        {
            if (fontFamily && fontFamily[0] != u'\0') return Typography::ResolveFamily(fontFamily);

            const SChar* configured = g_frameState->DefaultFontFamily;
            if (configured[0] != u'\0') return Typography::ResolveFamily(configured);
            return Typography::FamilyName(Typography::FontRole::UI);
        }

        u16 ResolveSize(u16 fontSize)
        {
            if (fontSize > 0) return fontSize;
            u16 configured = g_frameState->DefaultFontSize;
            return configured > 0 ? configured : c_fallbackFontSize;
        }

        u16 SaturateDimension(f32 value)
        {
            if (value <= 0.0f) return 0;
            return (u16)min(65535u, (u32)ceilf(value));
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
                ResetShapeCache();
            }

            ShapeRequest normalized = request;
            normalized.FontFamily = ResolveFamily(request.FontFamily);
            normalized.FontSize = ResolveSize(request.FontSize);
            normalized.StyleFlags = FontStyleFlags(request.StyleFlags);
            if (!normalized.Spans) normalized.SpanCount = 0;
            for (u32 i = 0; i < normalized.SpanCount; i++)
            {
                if (!DecorationStyleFlags(normalized.Spans[i].StyleFlags)) continue;
                StyleSpan* spans = SArena_PushArray<StyleSpan>(arena, normalized.SpanCount);
                for (u32 j = 0; j < normalized.SpanCount; j++)
                {
                    spans[j] = normalized.Spans[j];
                    spans[j].StyleFlags = FontStyleFlags(spans[j].StyleFlags);
                }
                normalized.Spans = spans;
                break;
            }

            const u64 hash = ShapeRequestHash(normalized, normalized.FontFamily);
            const u32 cachedIndex = g_shapeCache.Index.Find(hash, [&](u32 entryIndex)
            {
                return ShapeRequestMatches(g_shapeCache.Entries[entryIndex].Key, normalized, normalized.FontFamily, hash);
            });
            if (cachedIndex != UINT32_MAX)
            {
                BorrowShape(g_shapeCache.Entries[cachedIndex], outText);
                return true;
            }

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

            // A shape that can't be cached gives back what it took from the cache.
            const SArenaTemp cacheStart = SArena_BeginTemp(g_shapeCache.Arena);
            ShapedText shaped = {};
            if (!ShapeUncached(normalized, g_shapeCache.Arena, &shaped))
            {
                SArena_EndTemp(cacheStart);
                return false;
            }

            const u32 entryIndex = g_shapeCache.Count;
            CachedShape& cached = g_shapeCache.Entries[entryIndex];
            if (!StoreShapeCacheKey(g_shapeCache.Arena, c_shapeCacheBudget, normalized, normalized.FontFamily, hash, &cached.Key))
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

        bool ShapeOwned(const ShapeRequest& request, SArena* arena, ShapedText* outText)
        {
            ShapedText view = {};
            if (!Shape(request, arena, &view))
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

        void Draw(ShapedText* shaped, const SChar* characters, f32 originX, f32 baselineY, Color color, u16 decorations,
            const PaintSpan* paints, u32 paintCount, u32 rangeStart, u32 rangeLength, const u32* visualClusters, u32 visualClusterCount)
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
                if (!LogicalVerticalRangeIntersectsClip(clip, baselineY - maxAscent - verticalMargin,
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

            const u32 monochromeShading = Backend::MonochromeShading(translationOnly);
            GlyphPlacer placer = { translationOnly, false, g_frameState->DpiScale };
            DrawListReserveGlyphs(shaped->GlyphCount);

            const ShapedRun* runs = shaped->Runs;
            const ShapedGlyph* glyphs = shaped->Glyphs;
            const ClusterPaint paint = { color, DecorationStyleFlags(decorations), paints, paints ? paintCount : 0 };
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
                    runIndex = cluster->RunIndex;
                    physicalSize64 = Backend::PhysicalSize64(run);
                    const f32 pad = max(run.Metrics.LineHeight * 0.5f, 4.0f);
                    runVerticallyInside = LogicalVerticalRangeInsideClip(clip, baselineY - run.Metrics.Ascent - pad,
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
                    || !LogicalHorizontalRangeInsideClip(clip, originX + cluster->X, originX + cluster->X + cluster->Advance);

                if (cluster->IsColor && characters && cluster->TextLength > 0 && cluster->TextStart + cluster->TextLength <= shaped->TextLength)
                {
                    const GlyphAtlas::Placement placement = placer.Resolve(originX + cluster->X, baselineY);
                    const GlyphAtlas::Entry* entry = GlyphAtlas::AcquireCluster(run.FontId, run.FontHandle, characters + cluster->TextStart,
                        cluster->TextLength, physicalSize64, placement);
                    if (entry) PushGlyph(entry, placement, packedColor, monochromeShading, cpuCull);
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
                    if (entry) PushGlyph(entry, placement, packedColor, monochromeShading, cpuCull || !ownRun);
                }
            }

            DrawDecorations(*shaped, filter, originX, baselineY, paint);
        }

        void DrawShaped(ShapedText* shaped, const SChar* characters, u32 start, u32 length, Rect32 rect, Color color, u16 decorations,
            const PaintSpan* paints, u32 paintCount, TextAlign align, TextOverflow overflow, const u32* visualClusters = nullptr,
            u32 visualClusterCount = 0)
        {
            if (!shaped || !g_frameState || shaped->TextLength == 0) return;
            start = min(start, shaped->TextLength);
            length = min(length, shaped->TextLength - start);
            if (length == 0 || (color.A == 0 && paintCount == 0)) return;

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
            Draw(shaped, characters, originX, baselineY, color, decorations, paints, paintCount, start, length, visualClusters, visualClusterCount);
            if (clip) PopClipRect();
        }

        void DrawRange(ShapedText* shaped, const SChar* characters, u32 start, u32 length, Rect32 rect, Color color, TextAlign align,
            TextOverflow overflow, const u32* visualClusters, u32 visualClusterCount, u16 decorations, const PaintSpan* paints, u32 paintCount)
        {
            DrawShaped(shaped, characters, start, length, rect, color, decorations, paints, paintCount, align, overflow, visualClusters,
                visualClusterCount);
        }
    }

    namespace
    {
        void DrawEllipsized(Text::ShapedText* shaped, const SChar* characters, Rect32 rect, Color color, u16 decorations,
            const Text::PaintSpan* paints, u32 paintCount, const Text::ShapeRequest& request, TextAlign align)
        {
            const f32 available = (f32)(rect.Right - rect.Left);
            if (available <= 0.0f) return;
            if (shaped->Width <= available)
            {
                Text::DrawShaped(shaped, characters, 0, shaped->TextLength, rect, color, decorations, paints, paintCount, align,
                    TextOverflow::Hidden);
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
                const ClusterPaint paint = { color, Text::DecorationStyleFlags(decorations), paints, paintCount };
                const u32 last = prefix ? prefix - 1 : 0;
                PushClipRect(rect);
                if (prefix) Text::Draw(shaped, characters, prefixX - prefixLeft, baselineY, color, decorations, paints, paintCount, 0, prefix);
                Text::Draw(&marker, &c_ellipsis, markerX, baselineY, paint.ColorAt(last), paint.DecorationsAt(last));
                PopClipRect();
            }
            Text::Release(&marker);
            SArena_EndTemp(temp);
        }
    }

    void DrawString(SString text, Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize, TextAlign align, TextOverflow overflow,
        u16 styleFlags)
    {
        DrawString(text, rect, color, nullptr, 0, fontFamily, fontSize, align, overflow, styleFlags);
    }

    void DrawString(SString text, Rect32 rect, Color defaultColor, const TextSpan* spans, u32 spanCount, const SChar* fontFamily,
        u16 fontSize, TextAlign align, TextOverflow overflow, u16 styleFlags)
    {
        if (!text.Data || text.Data->Length == 0 || !g_frameState) return;
        const u32 length = min(text.Data->Length, c_maxDrawnTextLength);
        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);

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
            const u16 flags = span.StyleFlags.Or(styleFlags);
            if (Text::FontStyleFlags(flags) != Text::FontStyleFlags(styleFlags) || span.FontSize || (span.FontFamily && span.FontFamily[0] != u'\0'))
                styles[styleCount++] = { start, end - start, Text::FontStyleFlags(flags), span.FontFamily, span.FontSize };
            if (span.TextColor || span.StyleFlags)
            {
                paints[paintCount++] = { start, end - start, span.TextColor,
                    span.StyleFlags ? Opt<u16>(Text::DecorationStyleFlags(flags)) : Opt<u16>{} };
            }
        }
        if (defaultColor.A == 0 && paintCount == 0)
        {
            SArena_EndTemp(temp);
            return;
        }

        const Text::ShapeRequest request = { text.Data->Base, length, fontFamily, fontSize, styleFlags, styles, styleCount };
        Text::ShapedText shaped = {};
        if (!Text::Shape(request, temp.Arena, &shaped))
        {
            SArena_EndTemp(temp);
            return;
        }
        if (overflow == TextOverflow::Ellipsis)
            DrawEllipsized(&shaped, text.Data->Base, rect, defaultColor, styleFlags, paints, paintCount, request, align);
        else Text::DrawShaped(&shaped, text.Data->Base, 0, length, rect, defaultColor, styleFlags, paints, paintCount, align, overflow);
        Text::Release(&shaped);
        SArena_EndTemp(temp);
    }

    Size16 MeasureString(const SChar* characters, u32 length, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!characters || length == 0 || !g_frameState) return {};
        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);
        const Text::ShapeRequest request = { characters, min(length, c_maxDrawnTextLength), fontFamily, fontSize, styleFlags, nullptr, 0 };
        Text::ShapedText shaped = {};
        Size16 result = {};
        if (Text::Shape(request, temp.Arena, &shaped))
        {
            result = { Text::SaturateDimension(shaped.Width), Text::SaturateDimension(shaped.PrimaryMetrics.LineHeight) };
            Text::Release(&shaped);
        }
        SArena_EndTemp(temp);
        return result;
    }

    Size16 MeasureString(SString text, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!text.Data || text.Data->Length == 0) return {};
        return MeasureString(text.Data->Base, text.Data->Length, fontFamily, fontSize, styleFlags);
    }

    void DrawIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign align)
    {
        if (DrawImageIcon(icon, rect, color, fontSize, align)) return;
        if (!icon || color.A == 0 || !g_frameState) return;

        const Icons::Symbol symbol = Icons::Resolve(icon);
        if (symbol.Kind == Icons::SymbolKind::None) return;

        const u16 size = Text::ResolveSize(fontSize);
        u8 hAlign = 0;
        u8 vAlign = 0;
        DecomposeTextAlign(align, hAlign, vAlign);

        if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
        {
            Text::Backend::DrawSystemSymbol(symbol.SystemName, rect, color, size, hAlign, vAlign);
            return;
        }
        if (symbol.Kind != Icons::SymbolKind::GlyphInFamily) return;

        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);
        SChar characters[2] = {};
        u32 characterCount = 0;
        Text::ShapedText shaped = {};
        if (!ShapeGlyphIcon(symbol.Glyph, size, temp.Arena, characters, &characterCount, &shaped))
        {
            SArena_EndTemp(temp);
            return;
        }

        f32 originX = (f32)rect.Left;
        f32 baselineY = ResolveIconBaselineY(rect, shaped.PrimaryMetrics, vAlign);
        if (hAlign != 0 || vAlign != 0)
        {
            f32 inkLeft = 0.0f;
            f32 inkTop = -shaped.PrimaryMetrics.Ascent;
            f32 inkRight = shaped.Width;
            f32 inkBottom = shaped.PrimaryMetrics.LineHeight - shaped.PrimaryMetrics.Ascent;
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
        InlineMetrics imageMetrics = {};
        if (MeasureImageIcon(icon, fontSize, &imageMetrics)) return imageMetrics;
        if (!icon || !g_frameState) return {};

        const Icons::Symbol symbol = Icons::Resolve(icon);
        if (symbol.Kind == Icons::SymbolKind::None) return {};

        const u16 size = Text::ResolveSize(fontSize);
        const FontMetrics strut = StrutMetrics(size);

        if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
        {
            Size16 natural = {};
            if (!Text::Backend::MeasureSystemSymbol(symbol.SystemName, size, &natural)) return {};
            return ResolveIconBox(natural, strut, strut);
        }
        if (symbol.Kind != Icons::SymbolKind::GlyphInFamily) return {};

        const SArenaTemp temp = SArena_BeginTemp(g_frameState->FrameArena);
        SChar characters[2] = {};
        u32 characterCount = 0;
        Text::ShapedText shaped = {};
        if (!ShapeGlyphIcon(symbol.Glyph, size, temp.Arena, characters, &characterCount, &shaped))
        {
            SArena_EndTemp(temp);
            return {};
        }

        const Size16 natural = {
            Text::SaturateDimension(shaped.Width),
            Text::SaturateDimension(shaped.PrimaryMetrics.LineHeight),
        };
        const InlineMetrics result = ResolveIconBox(natural, shaped.PrimaryMetrics, strut);
        Text::Release(&shaped);
        SArena_EndTemp(temp);
        return result;
    }

    InlineMetrics MeasureInlineText(SString string, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        const InlineFaces faces = ResolveInlineFaces(fontFamily, fontSize, styleFlags);
        const Size16 natural = string.Data ? MeasureString(string.Data->Base, string.Data->Length, fontFamily, faces.Size, styleFlags) : Size16{};
        return InlineTextBox(natural, faces);
    }

    u16 MeasureInlineLineHeight(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        return MeasureInlineFaceMetrics(fontFamily, fontSize, styleFlags).LineBox.Height;
    }

    InlineMetrics MeasureInlineFaceMetrics(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        const InlineFaces faces = ResolveInlineFaces(fontFamily, fontSize, styleFlags);
        return InlineTextBox({ 0, Text::SaturateDimension(faces.Content.LineHeight) }, faces);
    }
}
