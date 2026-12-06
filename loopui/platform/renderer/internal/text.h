#pragma once

#include "loopui/platform/renderer/text_internal.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"

namespace Renderer::Text
{
    struct ShapedGlyph
    {
        f32 X;
        f32 Y;
        GlyphAtlas::GlyphRecordId RecordId;
        u16 GlyphIndex;
        u16 RunIndex;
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

    const SChar* ResolveFamily(const SChar* fontFamily);
    u16 ResolveSize(u16 fontSize);
    u16 SaturateDimension(f32 value);
    inline u16 FontStyleFlags(u16 styleFlags) { return styleFlags & (TextStyle_Bold | TextStyle_Italic); }

    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    void ClearCache();
    void BindGlyphRecords(ShapedText* text);
    void Draw(ShapedText* text, const SChar* characters, f32 originX, f32 baselineY, Color color, const StyleSpan* colorSpans = nullptr,
        u32 colorSpanCount = 0, u32 rangeStart = 0, u32 rangeLength = UINT32_MAX, const u32* visualClusters = nullptr,
        u32 visualClusterCount = 0);

    void AllocateShapeStorage(SArena* arena, u32 glyphCount, u32 clusterCount, u32 runCount, u32 textLength, bool allocateCaretOffsets,
        ShapedText* shaped);
    void FinalizeClusters(ShapedText* shaped);
}

namespace Renderer::Text::Backend
{
    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    void RetainOwner(void* owner);
    void ReleaseOwner(void* owner);
    u16 PhysicalSize64(const ShapedRun& run);
    u32 MonochromeShading(bool translationOnly);
    bool ShapeInkBounds(const ShapedText& shaped, f32* outLeft, f32* outRight);
    bool DrawSystemSymbol(const SChar* systemName, Rect32 rect, Color color, u16 size, u8 horizontalAlign, u8 verticalAlign);
    bool MeasureSystemSymbol(const SChar* systemName, u16 size, Size16* outNatural);
}
