#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/renderer/glyph_atlas.h"
#include "loopui/platform/renderer/types.h"

namespace Renderer::Text
{
    struct StyleSpan
    {
        u32 Start;
        u32 Length;
        Color TextColor;
        u16 StyleFlags;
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

    struct ShapedGlyph
    {
        f32 X;
        f32 Y;
        GlyphAtlas::GlyphRecordId RecordId;
        u16 GlyphIndex;
        u16 RunIndex;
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

    struct ShapedRun
    {
        const void* FontHandle;
        u64 FontId;
        FontMetrics Metrics;
        u32 GlyphStart;
        u32 GlyphCount;
        f32 FontSize;
        u16 StyleFlags;
        u8 BidiLevel;
    };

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

    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    bool ShapeOwned(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    void Release(ShapedText* text);
    void ClearCache();
    void BindGlyphRecords(ShapedText* text);
    void Draw(ShapedText* text, const SChar* characters, f32 originX, f32 baselineY, Color color, const StyleSpan* colorSpans = nullptr,
        u32 colorSpanCount = 0, u32 rangeStart = 0, u32 rangeLength = UINT32_MAX, const u32* visualClusters = nullptr,
        u32 visualClusterCount = 0);

    u32 HitTestRange(const ShapedText& text, u32 start, u32 length, f32 x);
    void RangeBounds(const ShapedText& text, u32 start, u32 length, f32* outLeft, f32* outRight);
}

namespace Renderer::Text::Backend
{
    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    void RetainOwner(void* owner);
    void ReleaseOwner(void* owner);
    u16 PhysicalSize64(const ShapedRun& run);
    u32 MonochromeShading(bool translationOnly);
}

namespace Renderer
{
    void DrawShapedRange(
        Text::ShapedText* shaped,
        const SChar* characters,
        u32 start, u32 length,
        Rect32 rect, Color color,
        TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible,
        const u32* visualClusters = nullptr, u32 visualClusterCount = 0
    );
}
