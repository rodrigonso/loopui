#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/utils.h"
#include "loopui/renderer/types.h"

namespace Renderer::Text
{
    inline u8 SanitizeFontStyle(u8 style) { return (u8)(style & (FontStyle_Bold | FontStyle_Italic)); }
    inline u8 SanitizeDecorations(u8 decorations)
    {
        return (u8)(decorations & (TextDecoration_Underline | TextDecoration_DoubleUnderline | TextDecoration_Strikethrough
                                   | TextDecoration_WavyUnderline | TextDecoration_DashedUnderline));
    }

    inline bool HasVisiblePaint(Color color, u8 decorations, Opt<Color> decorationColor, u32 paintCount)
    {
        if (color.A != 0 || paintCount != 0) return true;
        return SanitizeDecorations(decorations) != TextDecoration_None && decorationColor && decorationColor->A != 0;
    }

    inline f32 ResolveTabStop(const FontSpec& font, f32 spaceWidth)
    {
        const f32 space = spaceWidth > 0.0f ? spaceWidth : (f32)font.Size * 0.35f;
        const f32 step = (space + (font.LetterSpacing > 0.0f ? font.LetterSpacing : 0.0f)) * (f32)font.TabSpaces;
        return step > 1.0f ? step : 1.0f;
    }

    inline u64 HashFontSpec(const FontSpec& font, u64 seed = c_hash64Offset)
    {
        if (font.HasDefaultStyle())
        {
            const u64 packed = (u64)font.Size | ((u64)FontWeight::Regular << 16);
            const u64 hash = Hash64Value(0u, Hash64Value(packed, seed));
            return Hash64Value(Font::Hash(font.Family), hash);
        }
        const u64 packed = (u64)font.Size | ((u64)font.ResolvedWeight() << 16) | ((u64)(font.IsItalic() ? 1u : 0u) << 32)
                           | ((u64)font.ResolvedFeatures() << 40) | ((u64)font.ResolvedTabSpaces() << 48);
        u64 hash = Hash64Value(packed, seed);
        const f32 spacing = font.ResolvedLetterSpacing();
        u32 spacingBits = 0;
        memcpy(&spacingBits, &spacing, sizeof(spacingBits));
        hash = Hash64Value(spacingBits, hash);
        return Hash64Value(Font::Hash(font.Family), hash);
    }

    struct StyleSpan
    {
        u32 Start = 0;
        u32 Length = 0;
        FontSpec Font = {};
    };

    struct PaintSpan
    {
        u32 Start = 0;
        u32 Length = 0;
        Opt<Color> TextColor = {};
        Opt<u8> Decorations = {};
        Opt<Color> DecorationColor = {};
        f32 DecorationThickness = 0.0f;
    };

    struct ShapeRequest
    {
        const SChar* Text = nullptr;
        u32 Length = 0;
        FontSpec Font = {};
        const StyleSpan* Spans = nullptr;
        u32 SpanCount = 0;
    };

    struct ShapedCluster
    {
        u32 TextStart;
        u32 GlyphStart;
        f32 X;
        f32 Advance;
        u16 TextLength;
        u16 GlyphCount;
        u16 RunIndex;
        u8 BidiLevel;
        u8 IsColor : 1;
    };

    struct ShapedGlyph;
    struct ShapedRun;

    struct ShapedText
    {
        ShapedGlyph* Glyphs;
        ShapedCluster* Clusters;
        u32* LogicalClusters;
        ShapedRun* Runs;
        f32* CaretOffsets;
        u32 GlyphCount;
        u32 ClusterCount;
        u32 RunCount;
        u32 TextLength;
        f32 Width;
        FontMetrics PrimaryMetrics;
        u32 RasterGeneration;
        void* BackendOwner;
        u8 OwnsBackendOwner : 1;
        u8 HasRtl : 1;
    };

    enum class ShapeCacheMode : u8 { Shared, LookupOnly };
    bool ShapeOwned(const ShapeRequest& request, SArena* arena, ShapedText* outText, ShapeCacheMode mode = ShapeCacheMode::Shared);
    bool MeasureTransientWidth(const ShapeRequest& request, f32& width);
    void Release(ShapedText* text);
    void DrawRange(ShapedText* shaped, const SChar* characters, u32 start, u32 length, Physical::Rect rect, Color color,
        TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible,
        const u32* visualClusters = nullptr, u32 visualClusterCount = 0, u8 decorations = TextDecoration_None,
        const PaintSpan* paints = nullptr, u32 paintCount = 0, Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f);

    u32 HitTestRange(const ShapedText& text, u32 start, u32 length, f32 x);
    void RangeBounds(const ShapedText& text, u32 start, u32 length, f32* outLeft, f32* outRight);
}
