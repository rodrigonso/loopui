#pragma once

#include "loopui/platform/renderer/shaped_text_internal.h"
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

    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    void ClearCache();
    void BindGlyphRecords(ShapedText* text);
    void Draw(ShapedText* text, const SChar* characters, f32 originX, f32 baselineY, Color color, const StyleSpan* colorSpans = nullptr,
        u32 colorSpanCount = 0, u32 rangeStart = 0, u32 rangeLength = UINT32_MAX, const u32* visualClusters = nullptr,
        u32 visualClusterCount = 0);
}

namespace Renderer::Text::Backend
{
    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText);
    void RetainOwner(void* owner);
    void ReleaseOwner(void* owner);
    u16 PhysicalSize64(const ShapedRun& run);
    u32 MonochromeShading(bool translationOnly);
}
