#include "loopui/pch.h"
#include "loopui/platform/renderer/internal/text_shaper.h"

#include "loopui/core/utils.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/text_policy.h"

namespace Renderer
{
    u32 GetFontMetricsGeneration() { return GlyphAtlas::GetMetricsGeneration(); }

    namespace
    {
        constexpr u32 c_maxDrawnTextLength = 4096;
        constexpr SChar c_ellipsis = u'\u2026';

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

        struct ClusterColor
        {
            Color Default;
            const Text::StyleSpan* Spans;
            u32 SpanCount;

            Color At(u32 position) const
            {
                for (u32 i = 0; i < SpanCount; i++)
                {
                    if (position >= Spans[i].Start && position - Spans[i].Start < Spans[i].Length) return Spans[i].TextColor;
                }
                return Default;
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
            if (!TextPolicy::HasDecoration(styleFlags) || drawWidth <= 0.0f) return;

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

        void DrawDecorations(const Text::ShapedText& shaped, const ClusterFilter& filter, f32 originX, f32 baselineY, const ClusterColor& colors)
        {
            const Text::ShapedRun* runs = shaped.Runs;
            bool decorated = false;
            for (u32 i = 0; i < shaped.RunCount && !decorated; i++) decorated = TextPolicy::HasDecoration(runs[i].StyleFlags);
            if (!decorated) return;

            for (u32 drawIndex = 0; drawIndex < filter.Count;)
            {
                const Text::ShapedCluster* first = filter.At(drawIndex);
                if (!first || !TextPolicy::HasDecoration(runs[first->RunIndex].StyleFlags))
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
                    if (cluster->RunIndex != first->RunIndex || cluster->X > end + 0.5f || cluster->X + cluster->Advance < start - 0.5f) break;
                    start = min(start, cluster->X);
                    end = max(end, cluster->X + cluster->Advance);
                }

                const Text::ShapedRun& run = runs[first->RunIndex];
                DrawRunDecorations(originX + start, baselineY, end - start, colors.At(first->TextStart), run.Metrics, run.StyleFlags);
                drawIndex = next;
            }
        }

        u32 FitPrefix(const Text::ShapedText& shaped, f32 budget)
        {
            u32 position = 0;
            f32 width = 0.0f;
            for (u32 logicalIndex = 0; logicalIndex < shaped.ClusterCount && position < shaped.TextLength; logicalIndex++)
            {
                const u32 clusterIndex = shaped.LogicalClusters ? shaped.LogicalClusters[logicalIndex] : logicalIndex;
                if (clusterIndex >= shaped.ClusterCount) continue;
                const Text::ShapedCluster& cluster = shaped.Clusters[clusterIndex];
                if (cluster.TextStart < position) continue;
                if (cluster.TextStart != position || width + cluster.Advance > budget) break;
                width += cluster.Advance;
                position += cluster.TextLength;
            }
            return position;
        }

        void DrawUniform(const SChar* characters, u32 length, Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize, TextAlign align,
            TextOverflow overflow, u16 styleFlags)
        {
            if (!characters || length == 0 || color.A == 0 || !g_frameState) return;
            length = min(length, c_maxDrawnTextLength);
            SArenaScope arena(g_frameState->FrameArena);

            const Text::ShapeRequest request = { characters, length, fontFamily, fontSize, styleFlags, nullptr, 0 };
            Text::ShapedText shaped = {};
            Text::ShapedText ellipsis = {};
            Text::ShapedText trimmed = {};
            if (!Text::Shape(request, arena, &shaped))
            {
                return;
            }

            if (overflow == TextOverflow::Ellipsis)
            {
                Text::ShapeRequest ellipsisRequest = request;
                ellipsisRequest.Text = &c_ellipsis;
                ellipsisRequest.Length = 1;
                Text::Shape(ellipsisRequest, arena, &ellipsis);
            }

            const TextPolicy::OverflowPlan plan =
                TextPolicy::PlanOverflow(overflow, rect, shaped.Width, shaped.PrimaryMetrics.LineHeight, ellipsis.Width);
            Text::ShapedText* drawn = &shaped;
            const SChar* drawnCharacters = characters;
            if (plan.Action == TextPolicy::OverflowAction::Trim)
            {
                const u32 prefixLength = FitPrefix(shaped, plan.TrimBudget);
                SChar* prefix = (SChar*)SArena_Alloc(arena, (size_t)(prefixLength + 1) * sizeof(SChar), alignof(SChar));
                if (prefixLength) memcpy(prefix, characters, (size_t)prefixLength * sizeof(SChar));
                prefix[prefixLength] = c_ellipsis;

                Text::ShapeRequest trimmedRequest = request;
                trimmedRequest.Text = prefix;
                trimmedRequest.Length = prefixLength + 1;
                if (Text::Shape(trimmedRequest, arena, &trimmed))
                {
                    drawn = &trimmed;
                    drawnCharacters = prefix;
                }
                else drawn = nullptr;
            }

            if (drawn && plan.Action != TextPolicy::OverflowAction::Skip)
            {
                u8 horizontal = 0;
                u8 vertical = 0;
                DecomposeTextAlign(align, horizontal, vertical);
                const f32 originX = TextPolicy::ResolveOriginX(rect, drawn->Width, horizontal);
                const f32 baselineY = TextPolicy::ResolveBaselineY(rect, drawn->PrimaryMetrics, vertical);
                if (plan.Clip) PushClipRect(rect);
                Text::Draw(drawn, drawnCharacters, originX, baselineY, color);
                if (plan.Clip) PopClipRect();
            }

            Text::Release(&trimmed);
            Text::Release(&ellipsis);
            Text::Release(&shaped);
        }

        template <typename Range, typename StyleOf>
        void DrawStyled(SString text, Rect32 rect, Color defaultColor, const Range* ranges, u32 rangeCount, const SChar* fontFamily, u16 fontSize,
            u16 styleFlags, StyleOf styleOf)
        {
            if (!text.Data || text.Data->Length == 0 || !g_frameState) return;
            const u32 length = min(text.Data->Length, c_maxDrawnTextLength);
            SArenaScope arena(g_frameState->FrameArena);

            Text::StyleSpan* spans = ranges && rangeCount
                ? (Text::StyleSpan*)SArena_Alloc(arena, (size_t)rangeCount * sizeof(Text::StyleSpan), alignof(Text::StyleSpan))
                : nullptr;
            u32 spanCount = 0;
            u32 cursor = 0;
            for (u32 i = 0; spans && i < rangeCount; i++)
            {
                const u32 start = max(cursor, ranges[i].StartPosition);
                if (start >= length) break;
                const u64 rawEnd = (u64)ranges[i].StartPosition + ranges[i].Length;
                const u32 end = rawEnd > length ? length : (u32)rawEnd;
                if (start >= end) continue;
                spans[spanCount++] = { start, end - start, ranges[i].TextColor, styleOf(ranges[i]) };
                cursor = end;
            }

            const Text::ShapeRequest request = { text.Data->Base, length, fontFamily, fontSize, styleFlags, spans, spanCount };
            Text::ShapedText shaped = {};
            if (Text::Shape(request, arena, &shaped))
            {
                Text::Draw(&shaped, text.Data->Base, (f32)rect.Left, (f32)rect.Top + shaped.PrimaryMetrics.Ascent, defaultColor, spans, spanCount);
                Text::Release(&shaped);
            }
        }
    }

    void Text::Draw(ShapedText* shaped, const SChar* characters, f32 originX, f32 baselineY, Color color, const StyleSpan* colorSpans,
        u32 colorSpanCount, u32 rangeStart, u32 rangeLength, const u32* visualClusters, u32 visualClusterCount)
    {
        if (!shaped || !g_frameState) return;
        BindGlyphRecords(shaped);
        rangeStart = min(rangeStart, shaped->TextLength);
        const ClusterFilter filter = {
            shaped,
            visualClusters,
            visualClusters ? visualClusterCount : shaped->ClusterCount,
            rangeStart,
            rangeStart + min(rangeLength, shaped->TextLength - rangeStart),
        };

        const bool translationOnly = IsTranslationOnly(g_frameState->CurrentTransform);
        const u32 monochromeShading = Backend::MonochromeShading(translationOnly);
        const ClipEntry clip = DrawListCurrentClip();
        GlyphPlacer placer = { translationOnly, false, g_frameState->DpiScale };
        DrawListReserveGlyphs(shaped->GlyphCount);

        const ShapedRun* runs = shaped->Runs;
        const ShapedGlyph* glyphs = shaped->Glyphs;
        const ClusterColor colors = { color, colorSpans, colorSpans ? colorSpanCount : 0 };
        u32 runIndex = UINT32_MAX;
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
            }
            if (colors.SpanCount)
            {
                const Color resolved = colors.At(cluster->TextStart);
                if (resolved != clusterColor)
                {
                    clusterColor = resolved;
                    packedColor = PackGlyphColor(clusterColor, g_frameState->CurrentOpacity);
                }
            }
            if (clusterColor.A == 0) continue;
            const bool cpuCull = !LogicalHorizontalRangeInsideClip(clip, originX + cluster->X, originX + cluster->X + cluster->Advance);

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
                if (entry) PushGlyph(entry, placement, packedColor, monochromeShading, cpuCull);
            }
        }

        DrawDecorations(*shaped, filter, originX, baselineY, colors);
    }

    void DrawString(SString text, Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize, TextAlign align, TextOverflow overflow,
        u16 styleFlags)
    {
        if (!text.Data) return;
        DrawUniform(text.Data->Base, text.Data->Length, rect, color, fontFamily, fontSize, align, overflow, styleFlags);
    }

    void DrawString(SString text, Rect32 rect, Color defaultColor, const TextColorRange* colorRanges, u32 rangeCount, const SChar* fontFamily,
        u16 fontSize, u16 styleFlags)
    {
        DrawStyled(text, rect, defaultColor, colorRanges, rangeCount, fontFamily, fontSize, styleFlags,
            [styleFlags](const TextColorRange&) { return styleFlags; });
    }

    void DrawString(SString text, Rect32 rect, Color defaultColor, const TextStyleRange* styleRanges, u32 rangeCount, const SChar* fontFamily,
        u16 fontSize)
    {
        DrawStyled(text, rect, defaultColor, styleRanges, rangeCount, fontFamily, fontSize, TextStyle_None,
            [](const TextStyleRange& range) { return range.StyleFlags; });
    }

    void Text::DrawRange(ShapedText* shaped, const SChar* characters, u32 start, u32 length, Rect32 rect, Color color, TextAlign align,
        TextOverflow overflow, const u32* visualClusters, u32 visualClusterCount)
    {
        if (!shaped || !characters || length == 0 || color.A == 0 || !g_frameState) return;

        f32 left = 0.0f;
        f32 right = shaped->Width;
        if (start != 0 || length != shaped->TextLength) RangeBounds(*shaped, start, length, &left, &right);
        const f32 width = right - left;
        const f32 availableWidth = (f32)(rect.Right - rect.Left);

        u8 horizontal = 0;
        u8 vertical = 0;
        DecomposeTextAlign(align, horizontal, vertical);
        const f32 originX = TextPolicy::ResolveOriginX(rect, width, horizontal) - left;
        const f32 baselineY = TextPolicy::ResolveBaselineY(rect, shaped->PrimaryMetrics, vertical);
        const bool clip = overflow != TextOverflow::Visible
            && (width > availableWidth || shaped->PrimaryMetrics.LineHeight > (f32)(rect.Bottom - rect.Top));
        if (clip) PushClipRect(rect);
        Draw(shaped, characters, originX, baselineY, color, nullptr, 0, start, length, visualClusters, visualClusterCount);
        if (clip) PopClipRect();
    }

    Size16 MeasureString(const SChar* characters, u32 length, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!characters || length == 0 || !g_frameState) return {};
        SArenaScope arena(g_frameState->FrameArena);
        const Text::ShapeRequest request = { characters, min(length, c_maxDrawnTextLength), fontFamily, fontSize, styleFlags, nullptr, 0 };
        Text::ShapedText shaped = {};
        Size16 result = {};
        if (Text::Shape(request, arena, &shaped))
        {
            result = { TextPolicy::SaturateDimension(shaped.Width), TextPolicy::SaturateDimension(shaped.PrimaryMetrics.LineHeight) };
            Text::Release(&shaped);
        }
        return result;
    }

    Size16 MeasureString(SString text, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!text.Data || text.Data->Length == 0) return {};
        return MeasureString(text.Data->Base, text.Data->Length, fontFamily, fontSize, styleFlags);
    }

    namespace
    {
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
            faces.Size = TextPolicy::ResolveSize(fontSize);
            faces.Content = MeasureFontMetrics(fontFamily, faces.Size, styleFlags);

            const bool isStrutFace = (fontFamily == nullptr || fontFamily[0] == u'\0') && styleFlags == TextStyle_None;
            faces.Strut = isStrutFace ? faces.Content : StrutMetrics(faces.Size);
            return faces;
        }

        InlineMetrics InlineTextBox(Size16 natural, const InlineFaces& faces)
        {
            return TextPolicy::ResolveTextBox(natural, faces.Content, faces.Strut);
        }

        struct ImageIconBox
        {
            FontMetrics Strut = {};
            Size16 Natural = {};
        };

        bool ResolveImageIcon(Icons::Icon icon, u16 fontSize, ImageIconBox* out)
        {
            if (!Image::IsValid(icon.Bitmap)) return false;

            const u16 em = TextPolicy::ResolveSize(fontSize);
            out->Strut = StrutMetrics(em);

            Image::Info info = {};
            const bool measured = Image::GetInfo(icon.Bitmap, &info) && info.Width > 0 && info.Height > 0;
            const f32 aspect = measured ? (f32)info.Width / (f32)info.Height : 1.0f;

            out->Natural = { TextPolicy::SaturateDimension((f32)em * aspect), em };
            return true;
        }

        bool MeasureImageIcon(Icons::Icon icon, u16 fontSize, InlineMetrics* outMetrics)
        {
            ImageIconBox box = {};
            if (!outMetrics || !ResolveImageIcon(icon, fontSize, &box)) return false;

            *outMetrics = TextPolicy::ResolveIconBox(box.Natural, box.Strut, box.Strut);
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
            const f32 lineTop = TextPolicy::ResolveIconBaselineY(rect, box.Strut, vAlign) - box.Strut.Ascent;
            const f32 top = lineTop + (box.Strut.LineHeight - height) / 2.0f;
            const f32 left = TextPolicy::ResolveOriginX(rect, width, hAlign);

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

    void DrawIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign align)
    {
        if (DrawImageIcon(icon, rect, color, fontSize, align)) return;
        if (!icon || color.A == 0 || !g_frameState) return;

        const Icons::Symbol symbol = Icons::Resolve(icon);
        if (symbol.Kind == Icons::SymbolKind::None) return;

        const u16 size = TextPolicy::ResolveSize(fontSize);
        u8 hAlign = 0;
        u8 vAlign = 0;
        DecomposeTextAlign(align, hAlign, vAlign);

        if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
        {
            Text::Backend::DrawSystemSymbol(symbol.SystemName, rect, color, size, hAlign, vAlign);
            return;
        }
        if (symbol.Kind != Icons::SymbolKind::GlyphInFamily) return;

        SArenaScope arena(g_frameState->FrameArena);
        SChar characters[2] = {};
        u32 characterCount = 0;
        Text::ShapedText shaped = {};
        if (!ShapeGlyphIcon(symbol.Glyph, size, arena, characters, &characterCount, &shaped)) return;

        f32 originX = (f32)rect.Left;
        const f32 baselineY = TextPolicy::ResolveIconBaselineY(rect, shaped.PrimaryMetrics, vAlign);
        if (hAlign != 0)
        {
            f32 inkLeft = 0.0f;
            f32 inkRight = shaped.Width;
            Text::Backend::ShapeInkBounds(shaped, &inkLeft, &inkRight);
            if (hAlign == 1)
            {
                originX = ((f32)rect.Left + (f32)rect.Right) * 0.5f - (inkLeft + inkRight) * 0.5f;
            }
            else if (hAlign == 2)
            {
                originX = (f32)rect.Right - inkRight;
            }
        }

        Text::Draw(&shaped, characters, originX, baselineY, color);
        Text::Release(&shaped);
    }

    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize)
    {
        InlineMetrics imageMetrics = {};
        if (MeasureImageIcon(icon, fontSize, &imageMetrics)) return imageMetrics;
        if (!icon || !g_frameState) return {};

        const Icons::Symbol symbol = Icons::Resolve(icon);
        if (symbol.Kind == Icons::SymbolKind::None) return {};

        const u16 size = TextPolicy::ResolveSize(fontSize);
        const FontMetrics strut = StrutMetrics(size);

        if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
        {
            Size16 natural = {};
            if (!Text::Backend::MeasureSystemSymbol(symbol.SystemName, size, &natural)) return {};
            return TextPolicy::ResolveIconBox(natural, strut, strut);
        }
        if (symbol.Kind != Icons::SymbolKind::GlyphInFamily) return {};

        SArenaScope arena(g_frameState->FrameArena);
        SChar characters[2] = {};
        u32 characterCount = 0;
        Text::ShapedText shaped = {};
        if (!ShapeGlyphIcon(symbol.Glyph, size, arena, characters, &characterCount, &shaped)) return {};

        const Size16 natural = {
            TextPolicy::SaturateDimension(shaped.Width),
            TextPolicy::SaturateDimension(shaped.PrimaryMetrics.LineHeight),
        };
        const InlineMetrics result = TextPolicy::ResolveIconBox(natural, shaped.PrimaryMetrics, strut);
        Text::Release(&shaped);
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
        return InlineTextBox({ 0, TextPolicy::SaturateDimension(faces.Content.LineHeight) }, faces);
    }
}
