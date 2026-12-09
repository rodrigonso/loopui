#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/renderer/types.h"

namespace Renderer::Text
{
    inline constexpr u16 DecorationStyles = TextStyle_Underline | TextStyle_DoubleUnderline | TextStyle_Strikethrough;
    inline u16 FontStyleFlags(u16 styleFlags) { return styleFlags & (TextStyle_Bold | TextStyle_Italic); }
    inline u16 DecorationStyleFlags(u16 styleFlags) { return styleFlags & DecorationStyles; }

    struct StyleSpan
    {
        u32 Start;
        u32 Length;
        u16 StyleFlags;
        const SChar* FontFamily;
        u16 FontSize;
    };

    struct PaintSpan
    {
        u32 Start;
        u32 Length;
        Opt<Color> TextColor;
        Opt<u16> Decorations;
        Opt<Color> DecorationColor = {};
    };

    struct ShapeRequest
    {
        const SChar* Text;
        u32 Length;
        const SChar* FontFamily;
        u16 FontSize;
        u16 StyleFlags;
        const StyleSpan* Spans;
        u32 SpanCount;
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
    };

    bool ShapeOwned(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    void Release(ShapedText* text);
    void DrawRange(ShapedText* shaped, const SChar* characters, u32 start, u32 length, Rect32 rect, Color color,
        TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible,
        const u32* visualClusters = nullptr, u32 visualClusterCount = 0, u16 decorations = TextStyle_None,
        const PaintSpan* paints = nullptr, u32 paintCount = 0);

    u32 HitTestRange(const ShapedText& text, u32 start, u32 length, f32 x);
    void RangeBounds(const ShapedText& text, u32 start, u32 length, f32* outLeft, f32* outRight);
}
