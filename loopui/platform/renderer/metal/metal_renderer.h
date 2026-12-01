#pragma once

#if !defined(__OBJC__)
#error "The Metal renderer private header must be compiled as Objective-C++."
#endif
#if !__has_feature(objc_arc)
#error "The Metal renderer requires Objective-C ARC."
#endif

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <dispatch/dispatch.h>

#include <atomic>
#include <type_traits>

#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/utils.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/renderer/path_internal.h"
#include "loopui/platform/renderer/types.h"
#include "loopui/platform/renderer/shader_abi.h"
#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/image_cache.h"
#include "loopui/platform/renderer/shader_internal.h"

@interface LoopUIMetalOwner : NSObject
{
  @public
    std::atomic<float> GpuTimeMs;
    __strong id<MTLBuffer> InstanceBuffers[3];
    __strong id<MTLBuffer> ClipBuffers[3];
    __strong id<MTLBuffer> PathVertexBuffers[3];
    __strong id<MTLBuffer> PathIndexBuffers[3];
}

@property(nonatomic, strong) id<MTLDevice> Device;
@property(nonatomic, strong) id<MTLCommandQueue> CommandQueue;
@property(nonatomic, strong) id<MTLLibrary> Library;
@property(nonatomic, strong) dispatch_semaphore_t FrameSemaphore;

@property(nonatomic, strong) CAMetalLayer* Layer;
@property(nonatomic, strong) id<CAMetalDrawable> Drawable;
@property(nonatomic, strong) id<MTLTexture> Target;
@property(nonatomic, strong) id<MTLCommandBuffer> CommandBuffer;
@property(nonatomic, strong) id<MTLBlitCommandEncoder> UploadEncoder;
@property(nonatomic, strong) id<MTLRenderCommandEncoder> RenderEncoder;

@property(nonatomic, strong) id<MTLRenderPipelineState> QuadPipeline;
@property(nonatomic, strong) id<MTLRenderPipelineState> PathPipeline;

@property(nonatomic, strong) id<MTLBuffer> QuadVertexBuffer;
@property(nonatomic, strong) id<MTLBuffer> QuadIndexBuffer;
@property(nonatomic, strong) id<MTLBuffer> InstanceBuffer;
@property(nonatomic, strong) id<MTLBuffer> ClipBuffer;
@property(nonatomic, strong) id<MTLBuffer> PathVertexBuffer;
@property(nonatomic, strong) id<MTLBuffer> PathIndexBuffer;

@property(nonatomic, strong) id<MTLSamplerState> PointClampSampler;
@property(nonatomic, strong) id<MTLSamplerState> LinearClampSampler;
@property(nonatomic, strong) id<MTLSamplerState> PointRepeatSampler;
@property(nonatomic, strong) id<MTLTexture> WhiteTexture;
@property(nonatomic, strong) id<MTLTexture> NoiseTexture;

@property(nonatomic, strong) id<MTLComputePipelineState> DownscalePipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> KawasePipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> ComposePipeline;
@property(nonatomic, strong) id<MTLTexture> MaterialFullTexture;
@property(nonatomic, strong) id<MTLTexture> MaterialDownTexture;
@property(nonatomic, strong) id<MTLTexture> MaterialOutputTexture;
@property(nonatomic, strong) id<MTLTexture> TransparentTexture;
@property(nonatomic, strong) id<MTLTexture> ShaderBackdropTexture;

@property(nonatomic, strong) NSMutableArray<NSData*>* RegisteredFontData;

@end

namespace Renderer
{
    inline constexpr u32 c_maxTargets = 8;
    inline constexpr u32 c_maxFramesInFlight = 3;
    static_assert(c_maxFramesInFlight == 3);

    struct Target
    {
        bool InUse = false;
        void* NativeWindow = nullptr;
        void* LayerHandle = nullptr;
        void* TextureHandle = nullptr;
        u32 Width = 0;
        u32 Height = 0;
        bool HasCompletedFrame = false;
    };

    struct MaterialResources
    {
        u32 FullWidth = 0;
        u32 FullHeight = 0;
        u32 DownWidth = 0;
        u32 DownHeight = 0;
    };

    struct RendererState
    {
        void* OwnerHandle = nullptr;
        Target Targets[c_maxTargets] = {};
        Target* CurrentTarget = nullptr;

        u64 SubmittedFrameCount = 0;
        Color CurrentClearColor = {};
        bool FrameActive = false;
        bool RenderPassStarted = false;
        u32 FrameResourceIndex = 0;
        f32 WaitMs = 0.0f;

        MaterialResources Material = {};
        u32 ShaderBackdropWidth = 0;
        u32 ShaderBackdropHeight = 0;

        u32 InstanceBufferCapacity[c_maxFramesInFlight] = {};
        u32 ClipBufferCapacity[c_maxFramesInFlight] = {};
        u32 PathVertexBufferCapacity[c_maxFramesInFlight] = {};
        u32 PathIndexBufferCapacity[c_maxFramesInFlight] = {};

        bool InstanceShrinkPending[c_maxFramesInFlight] = {};
        bool ClipShrinkPending[c_maxFramesInFlight] = {};
        bool PathVertexShrinkPending[c_maxFramesInFlight] = {};
        bool PathIndexShrinkPending[c_maxFramesInFlight] = {};
        bool MaterialFullShrinkPending = false;
        bool MaterialDownShrinkPending = false;
        bool ShaderBackdropShrinkPending = false;
    };

    static_assert(std::is_trivially_destructible_v<RendererState>);

    inline RendererState* g_rendererState = nullptr;

    inline LoopUIMetalOwner* MetalOwner()
    {
        return g_rendererState && g_rendererState->OwnerHandle ? (__bridge LoopUIMetalOwner*)g_rendererState->OwnerHandle : nil;
    }

    inline void* MetalRetainObject(id object) { return object ? (__bridge_retained void*)object : nullptr; }

    inline id MetalObject(void* handle) { return handle ? (__bridge id)handle : nil; }

    inline void MetalReleaseObject(void** handle)
    {
        if (!handle || !*handle) return;
        id object = (__bridge_transfer id) * handle;
        *handle = nullptr;
        (void)object;
    }

    void SubmitFramePasses(u32 viewportWidth, u32 viewportHeight);

    id<MTLRenderCommandEncoder> MetalEnsureRenderEncoder(bool loadExistingColor);
    void MetalEndRenderEncoder();
    void MetalEnsureCorePipeline();
    void MetalEnsurePathPipeline();

    void InitializeTextResources(SArena* permanentArena);
    void ReleaseTextResources();
    void PrepareTextFrame();

    void MaterialReleaseResources();
    void SubmitMaterialPass(const MaterialPassData& pass);

    void CustomShaderReleaseResources();
    id<MTLTexture> MetalPrepareCustomShaderBackdrop(const CustomShaderPassData& pass);
    id<MTLTexture> MetalCustomShaderTransparentTexture();
}
