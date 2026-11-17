#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/types/arena.h"
#include "loopui/platform/renderer/shader_abi.h"

// Shared glyph residency, packing, eviction and scheduling. Backends create and upload
// pages and rasterize glyph content.
//
// The frame contract in one line: appending is safe whenever, evicting is safe only in
// BeginFrame. See Phase in glyph_atlas.cpp for why.

namespace Renderer::GlyphAtlas
{
    using GlyphRecordId = u32;
    inline constexpr GlyphRecordId InvalidGlyphRecord = 0;

    // ── Tunables ─────────────────────────────────────────────────────────────

    // Subpixel positions a glyph is quantized to. X only: baselines are snapped to whole
    // pixels, so a Y phase multiplies the key space for no perceptual gain. Skia and
    // WebRender both quantize X alone. PhaseY survives in the key so restoring a Y grid is
    // a change to this constant and nothing else.
    inline constexpr u32 c_subpixelPhaseCountX = 4;
    inline constexpr u32 c_subpixelPhaseCountY = 1;

    // Pages are fixed-size so that quad UVs, which are normalized when the quad is recorded
    // and consumed a whole frame later at submit, can use a compile-time reciprocal. A
    // growable atlas makes every recorded UV a hostage to the next allocation.
    inline constexpr u16 c_pageDimension = (u16)LoopUIGlyphAtlasDimension;

    // The reclaim unit. A page is a 4x4 grid of these; eviction takes a plot, never a page,
    // because one hot glyph per page makes whole-page eviction evict nothing at all.
    inline constexpr u16 c_plotDimension = 256;

    inline constexpr u32 c_plotsPerRow = c_pageDimension / c_plotDimension;
    inline constexpr u32 c_plotsPerPage = c_plotsPerRow * c_plotsPerRow;
    inline constexpr u32 c_maxPagesPerFormat = 6;

    // A plot's texels can still be read by a command buffer that has not retired, so a plot
    // is only evictable once this many frames have passed since it was last drawn from. Must
    // be >= the renderer's frames-in-flight depth; the backends static_assert that, since
    // c_maxFramesInFlight is not visible from portable code.
    inline constexpr u32 c_plotEvictionGraceFrames = 3;

    // Per frame, and deliberately small: every eviction costs a re-rasterization later, so
    // reclaiming greedily under pressure trades one stall for a sustained one.
    inline constexpr u32 c_maxEvictionsPerFrame = 2;

    // ── Types ────────────────────────────────────────────────────────────────

    enum class TexelFormat : u8
    {
        R8,
        BGRA8,
    };

    // Pixels handed back by a backend rasterizer. Rows are tight:
    // BytesPerRow == Width * the page format's texel size. The pixels live in the arena
    // passed to the rasterizer and are valid only until the atlas restores that arena.
    struct Raster
    {
        const u8* Pixels = nullptr;
        u16 Width = 0;
        u16 Height = 0;
        i16 OffsetX = 0;        // physical px from the pen baseline to the bitmap's left
        i16 OffsetY = 0;        // physical px from the baseline to the bitmap's top, usually negative
        u8 IsColor : 1 = false; // premultiplied color; drawn without tint
    };

    // FontId identifies the face for caching and must be stable for the life of the process;
    // FontHandle is the backend's own font object, forwarded to the rasterizer on a miss and
    // neither stored nor dereferenced by the atlas. The id keys, the handle draws — an id
    // alone cannot be turned back into a face once the backend's font cache has evicted it.
    struct GlyphRequest
    {
        u64 FontId;
        const void* FontHandle;
        u16 GlyphIndex;
        u16 PhysicalSize64;
        u8 PhaseX;
        u8 PhaseY;
    };

    struct ClusterRequest
    {
        u64 FontId;
        const void* FontHandle;
        const SChar* Units;
        u32 UnitCount;
        u16 PhysicalSize64;
        u8 PhaseX;
        u8 PhaseY;
    };

    struct SymbolRequest
    {
        const SChar* Name;
        u16 PhysicalSize64;
    };

    // What a recorder needs to emit a quad, and nothing more. The bookkeeping that decides
    // when this entry dies stays inside the module.
    struct Entry
    {
        void* PageHandle = nullptr; // bind as the quad's texture; cast to the native type
        u16 X = 0;
        u16 Y = 0;
        u16 Width = 0;
        u16 Height = 0;
        i16 OffsetX = 0;
        i16 OffsetY = 0;
        u8 IsColor : 1 = false;
    };

    // Measurement for named symbols, decoupled from residency.
    struct Metrics
    {
        u16 Width = 0;
        u16 Height = 0;
    };

    struct Placement
    {
        i32 BaselineX = 0;
        i32 BaselineY = 0;
        u8 PhaseX = 0;
        u8 PhaseY = 0;
    };

    // ── Lifecycle ────────────────────────────────────────────────────────────

    void Initialize(SArena* permanentArena);
    void Shutdown();

    // Pages and residency are gone; the metrics table survives, so measurement stays stable
    // across a device reset.
    void OnDeviceLost();

    // Gamma, ClearType level or pixel geometry changed, so every cached bitmap was rendered
    // with the wrong parameters. Invalidates pixels, keeps metrics.
    void OnRasterizationParamsChanged();

    // The only place eviction, slot-table growth and stale-slot sweeping may happen. Call
    // before any draw-list recording for the frame.
    void BeginFrame(SArena* frameArena, f32 dpiScale);

    // Call before the backend opens its render encoder / issues its submit, after which no
    // upload can land in this frame.
    void EndFrame();

    // ── Placement ────────────────────────────────────────────────────────────

    // Takes *physical* pixels: the transform and DPI multiply stay in the backend, which is
    // where the transform stack lives. Only the quantization is shared.
    Placement ResolvePlacement(f32 physicalX, f32 physicalY);
    void ResolvePlacementX(f32 physicalX, Placement* placement);
    void ResolvePlacementY(f32 physicalY, Placement* placement);

    // ── Acquisition ──────────────────────────────────────────────────────────
    //
    // Each rasterizes on miss, in this frame, and returns a resident entry. nullptr means
    // the thing has no pixels to draw — a space, a combining mark, an unavailable symbol,
    // or (rarely, and counted) an atlas too saturated to place it this frame. It never
    // means "come back next frame".

    const Entry* AcquireGlyph(u64 fontId, const void* fontHandle, u16 glyphIndex, u16 physicalSize64, Placement placement);
    GlyphRecordId ResolveGlyphRecord(u64 fontId, u16 glyphIndex, u16 physicalSize64);
    const Entry* AcquireGlyph(GlyphRecordId recordId, const void* fontHandle, Placement placement);
    const Entry* AcquireCluster(u64 fontId, const void* fontHandle, const SChar* units, u32 unitCount, u16 physicalSize64,
        Placement placement);
    const Entry* AcquireSymbol(const SChar* name, u16 physicalSize64);

    // ── Measurement ──────────────────────────────────────────────────────────
    //
    // Answered from the metrics table, so these are stable across eviction and cheap enough
    // to call from a measure pass. They rasterize on first sight and then never again.

    bool GetSymbolMetrics(const SChar* name, u16 physicalSize64, Metrics* outMetrics);

    // Bumped whenever a metric is learned for the first time or DPI changes. Cached layouts
    // compare against this so a measurement taken from an estimate is rebuilt once the real
    // advance arrives.
    u32 GetMetricsGeneration();
    u32 GetGlyphRecordGeneration();
}

namespace Renderer::GlyphAtlas::Backend
{
    // Asked once, at Initialize. D3D11 answers BGRA8: it packs ClearType's three coverage
    // channels into BGR and grayscale coverage into A of the same texel, and picks between
    // them per quad in the shader. Metal answers R8.
    TexelFormat MonochromePageFormat();

    // dimension is always c_pageDimension. nullptr on failure. Pages are destroyed only on
    // device loss and shutdown, so no in-flight command buffer can be reading a page that
    // goes away underneath it.
    void* CreatePage(TexelFormat format, u16 dimension);
    void DestroyPage(void** page);

    // Opens a native upload scope; a backend may take one blit encoder and one staging
    // region for the whole batch. Returns false when uploads cannot land right now — on
    // Metal, that means a render encoder is already open, which the frame protocol is
    // supposed to make impossible.
    bool BeginUploads();
    bool UploadPage(void* page, u16 x, u16 y, u16 width, u16 height, const u8* pixels, u32 bytesPerRow);
    void EndUploads();

    // false: cannot be rasterized, and the atlas will negative-cache it so the backend is
    // not asked again. true with Width == 0: legitimately blank, cached as a resident entry
    // with no pixels. Pixels must be allocated from the supplied arena.
    bool RasterizeGlyph(const GlyphRequest& request, SArena* arena, Raster* outRaster);
    bool RasterizeCluster(const ClusterRequest& request, SArena* arena, Raster* outRaster);
    bool RasterizeSymbol(const SymbolRequest& request, SArena* arena, Raster* outRaster);
}
