#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11_3.h>
#include <dxgi1_6.h>
#include <dwrite_3.h>
#include <d2d1_3.h>
#include <dwmapi.h>
#include <dcomp.h>
#include <Presentation.h>

#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"
#include "loopui/win32.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/types.h"
#include "loopui/platform/renderer/path_internal.h"
#include "loopui/platform/renderer/shader_abi.h"
#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/image_cache.h"

namespace Renderer
{
    inline constexpr u32 c_maxTargets = 8;
    inline constexpr u32 c_presentationBuffersPerWindow = 2;
    inline constexpr u32 c_presentationBufferOverAllocationPixels = 32;

    struct ProcessResources
    {
        IDWriteFactory3* DWriteFactory = nullptr;
        IDWriteFactory5* DWriteFactory5 = nullptr;
        IDWriteInMemoryFontFileLoader* InMemoryFontFileLoader = nullptr;
        IDWriteFontCollection* SystemFontCollection = nullptr;
        IDWriteFontCollection1* AppFontCollection = nullptr;
        static constexpr u32 c_maxAppFontFiles = 8;
        IDWriteFontFile* AppFontFiles[c_maxAppFontFiles] = {};
        u32 AppFontFileCount = 0;
    };

    struct DeviceResources
    {
        IDXGIFactory7* DXGIFactory = nullptr;
        ID3D11Device* Device = nullptr;
        ID3D11DeviceContext* Context = nullptr;

        // Window presentation, created with the first window target so a process that only
        // draws offscreen never needs a compositor.
        IPresentationFactory* PresentationFactory = nullptr;
        IDCompositionDevice* DCompDevice = nullptr;
        IPresentationManager* PresentationManager = nullptr;

        static constexpr u32 c_maxCachedFontMetrics = 48;
        struct CachedFontMetrics
        {
            SChar FontFamily[MAX_FONT_FAMILY_NAME];
            u16 FontSize;
            u16 StyleFlags;
            FontMetrics Metrics;
            u32 LastUsedFrame;
        };
        CachedFontMetrics FontMetricsCache[c_maxCachedFontMetrics];
        u8 FontMetricsCount = 0;
    };

    // A colour buffer a target draws into. A window's are presentation buffers; a texture
    // target's is a plain render target that ReadTarget copies from.
    struct ColorBuffer
    {
        ID3D11Texture2D* Texture = nullptr;
        ID3D11RenderTargetView* RTV = nullptr;
        IPresentationBuffer* PresentationBuffer = nullptr;
        HANDLE AvailableEvent = nullptr;
        u32 AllocatedWidth = 0;
        u32 AllocatedHeight = 0;
    };

    struct TextRenderingState
    {
        HMONITOR Monitor = nullptr;
        IDWriteRenderingParams3* RenderingParams = nullptr;
        f32 GammaRatios[4] = {};
        f32 ClearTypeEnhancedContrast = 0.0f;
        f32 GrayscaleEnhancedContrast = 0.0f;
        f32 ClearTypeLevel = 0.0f;
        DWRITE_PIXEL_GEOMETRY PixelGeometry = DWRITE_PIXEL_GEOMETRY_FLAT;
        u32 Generation = 0;
        u8 Dirty : 1 = true;
    };

    struct Target
    {
        bool InUse = false;
        // The window a window target presents to; null for a texture target.
        HWND NativeWindow = nullptr;

        // Empty until the first frame creates them, and again after a device loss.
        ColorBuffer Buffers[c_presentationBuffersPerWindow] = {};
        ColorBuffer* Current = nullptr;
        IPresentationSurface* PresentationSurface = nullptr;
        IDCompositionTarget* DCompTarget = nullptr;
        HANDLE DCompSurfaceHandle = nullptr;

        TextRenderingState TextRendering = {};

        // The last frame submitted to a texture target, which ReadTarget copies from.
        Size32 CompletedSize = {};
        bool HasCompletedFrame = false;
    };

    struct QuadPipeline
    {
        ID3D11VertexShader* VS = nullptr;
        ID3D11PixelShader* PS = nullptr;
        ID3D11InputLayout* InputLayout = nullptr;
        ID3D11Buffer* VertexBuffer = nullptr;
        ID3D11Buffer* IndexBuffer = nullptr;
        ID3D11Buffer* InstanceBuffer = nullptr;
        u32 InstanceBufferCapacity = 0;
        // The frame's clip table, a structured buffer both pipelines read at t4.
        ID3D11Buffer* ClipBuffer = nullptr;
        ID3D11ShaderResourceView* ClipBufferSRV = nullptr;
        u32 ClipBufferCapacity = 0;
        ID3D11Buffer* ConstantBuffer = nullptr;
        ID3D11BlendState* BlendState = nullptr;
        ID3D11RasterizerState* RasterizerState = nullptr;
        ID3D11SamplerState* Sampler = nullptr;
        ID3D11SamplerState* BackdropSampler = nullptr;
        ID3D11SamplerState* NoiseSampler = nullptr;
        ID3D11SamplerState* ImageSampler = nullptr;
        ID3D11Texture2D* WhiteTexture = nullptr;
        ID3D11ShaderResourceView* WhiteTextureSRV = nullptr;
        ID3D11Texture2D* NoiseTexture = nullptr;
        ID3D11ShaderResourceView* NoiseTextureSRV = nullptr;
        u8 Initialized : 1 = false;
    };

    // D2D targets are backed by D3D textures; staging owns the CPU readback copy.
    struct ColorGlyphResources
    {
        ID2D1Factory1* Factory = nullptr;
        ID2D1Device* Device = nullptr;
        ID2D1DeviceContext4* Context = nullptr;
        ID2D1SolidColorBrush* Brush = nullptr;
        ID3D11Texture2D* ScratchTexture = nullptr;
        ID2D1Bitmap1* ScratchTarget = nullptr;
        u32 ScratchWidth = 0;
        u32 ScratchHeight = 0;
        ID3D11Texture2D* StagingTexture = nullptr;
        u32 StagingWidth = 0;
        u32 StagingHeight = 0;
    };

    struct MaterialResources
    {
        ID3D11ComputeShader* KawaseBlurCS = nullptr;
        ID3D11ComputeShader* ComposeCS = nullptr;
        ID3D11ComputeShader* DownscaleCS = nullptr;
        ID3D11Texture2D* BlurTempTexture = nullptr;
        ID3D11Texture2D* BlurOutputTexture = nullptr;
        ID3D11Texture2D* BlurDownTexture = nullptr;
        ID3D11UnorderedAccessView* BlurTempUAV = nullptr;
        ID3D11UnorderedAccessView* BlurOutputUAV = nullptr;
        ID3D11UnorderedAccessView* BlurDownUAV = nullptr;
        ID3D11ShaderResourceView* BlurTempSRV = nullptr;
        ID3D11ShaderResourceView* BlurOutputSRV = nullptr;
        ID3D11ShaderResourceView* BlurDownSRV = nullptr;
        ID3D11Buffer* BlurConstBuffer = nullptr;
        ID3D11Buffer* ComposeConstBuffer = nullptr;
        ID3D11Buffer* DownscaleConstBuffer = nullptr;
        ID3D11SamplerState* BlurSampler = nullptr;
        u32 BlurTexWidth = 0;
        u32 BlurTexHeight = 0;
        u32 BlurDownWidth = 0;
        u32 BlurDownHeight = 0;
    };

    struct PathPipeline
    {
        ID3D11VertexShader* VS = nullptr;
        ID3D11PixelShader* PS = nullptr;
        ID3D11InputLayout* InputLayout = nullptr;
        ID3D11Buffer* VertexBuffer = nullptr; // dynamic, grows with PathVertices
        ID3D11Buffer* IndexBuffer = nullptr;  // dynamic, grows with PathIndices
        u32 VertexBufferCapacity = 0;
        u32 IndexBufferCapacity = 0;
        ID3D11Buffer* ConstantBuffer = nullptr; // viewW, viewH
        ID3D11BlendState* BlendState = nullptr;
        u8 Initialized : 1 = false;
    };

    struct RendererState
    {
        ProcessResources ProcessResources = {};
        DeviceResources DeviceResources = {};
        Target Targets[c_maxTargets] = {};
        // The target of the frame being recorded; null between frames.
        Target* CurrentTarget = nullptr;

        // GPU resources
        QuadPipeline Pipeline = {};
        PathPipeline PathPipeline = {};
        ColorGlyphResources ColorGlyph = {};
        MaterialResources Material = {};

        // GPU timing (D3D11 timestamp queries)
        static constexpr u32 c_gpuTimingFrames = 3;
        struct GpuTimingFrame
        {
            ID3D11Query* Disjoint = nullptr;
            ID3D11Query* TimestampBegin = nullptr;
            ID3D11Query* TimestampEnd = nullptr;
            bool Issued = false;
        };
        GpuTimingFrame GpuTiming[c_gpuTimingFrames] = {};
        u32 GpuTimingWriteIndex = 0;
        FrameTimings Timings = {};

        // EndFrame clears the target after its first timestamp, so the GPU time includes it.
        f32 ClearColor[4] = {};
    };
    inline RendererState* g_rendererState = nullptr;

    void SubmitFramePasses(u32 viewportW, u32 viewportH);
    void SubmitMaterialPass(const MaterialPassData& pass);

    // Submodule lifecycle hooks
    // Glyph atlas
    void InitializeGlyphAtlas(SArena* permanentArena);
    void OnGlyphAtlasDeviceLoss();
    void OnGlyphAtlasRenderingParamsChange();
    void ProcessPendingRasterizations();
    // Safe after partial initialization and repeated calls.
    void ReleaseColorGlyphResources();

    // Material compositing
    void MaterialReleaseResources();

    // Path
    void EnsurePathPipeline();
    void PathReleaseResources();
}
