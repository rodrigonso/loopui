#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/arena.h"

namespace Renderer::GlyphAtlas
{
    using GlyphRecordId = u32;
    inline constexpr GlyphRecordId InvalidGlyphRecord = 0;

    inline constexpr u32 c_subpixelPhaseCountX = 4;
    inline constexpr u32 c_subpixelPhaseCountY = 1;

    inline constexpr u16 c_pageDimension = 1024;

    inline constexpr u16 c_plotDimension = 256;

    inline constexpr u32 c_plotsPerRow = c_pageDimension / c_plotDimension;
    inline constexpr u32 c_plotsPerPage = c_plotsPerRow * c_plotsPerRow;
    inline constexpr u32 c_maxPagesPerFormat = 6;

    inline constexpr u32 c_plotEvictionGraceFrames = 3;

    inline constexpr u32 c_maxEvictionsPerFrame = 2;

    enum class TexelFormat : u8
    {
        R8,
        BGRA8,
    };

    struct Raster
    {
        const u8* Pixels = nullptr;
        u16 Width = 0;
        u16 Height = 0;
        i16 OffsetX = 0;
        i16 OffsetY = 0;
        u8 IsColor : 1 = false;
    };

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

    struct Entry
    {
        void* PageHandle = nullptr;
        u16 X = 0;
        u16 Y = 0;
        u16 Width = 0;
        u16 Height = 0;
        i16 OffsetX = 0;
        i16 OffsetY = 0;
        u8 IsColor : 1 = false;
    };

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

    void Initialize(SArena* permanentArena);
    void Shutdown();

    void OnDeviceLost();

    void OnRasterizationParamsChanged();
    void InvalidateMetrics();

    void BeginFrame(SArena* frameArena, f32 dpiScale);

    void EndFrame();

    Placement ResolvePlacement(f32 physicalX, f32 physicalY);
    void ResolvePlacementX(f32 physicalX, Placement* placement);
    void ResolvePlacementY(f32 physicalY, Placement* placement);

    const Entry* AcquireGlyph(u64 fontId, const void* fontHandle, u16 glyphIndex, u16 physicalSize64, Placement placement);
    GlyphRecordId ResolveGlyphRecord(u64 fontId, u16 glyphIndex, u16 physicalSize64);
    const Entry* AcquireGlyph(GlyphRecordId recordId, const void* fontHandle, Placement placement);
    const Entry* AcquireCluster(u64 fontId, const void* fontHandle, const SChar* units, u32 unitCount, u16 physicalSize64,
        Placement placement);
    const Entry* AcquireSymbol(const SChar* name, u16 physicalSize64);

    bool GetSymbolMetrics(const SChar* name, u16 physicalSize64, Metrics* outMetrics);

    u32 GetMetricsGeneration();
    u32 GetGlyphRecordGeneration();
}

namespace Renderer::GlyphAtlas::Backend
{
    TexelFormat MonochromePageFormat();

    void* CreatePage(TexelFormat format, u16 dimension);
    void DestroyPage(void** page);

    bool UploadPage(void* page, u16 x, u16 y, u16 width, u16 height, const u8* pixels, u32 bytesPerRow);

    bool RasterizeGlyph(const GlyphRequest& request, SArena* arena, Raster* outRaster);
    bool RasterizeCluster(const ClusterRequest& request, SArena* arena, Raster* outRaster);
    bool RasterizeSymbol(const SymbolRequest& request, SArena* arena, Raster* outRaster);
}
