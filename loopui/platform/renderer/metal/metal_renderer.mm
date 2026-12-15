#include "loopui/pch_platform.h"
#include "loopui/core/time.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/internal/material.h"
#include "loopui/platform/renderer/metal/metal_renderer_internal.h"
#include "loopui_metallib.h"
#include "loopui/platform/windowing/macos/macos_windowing_internal.h"

#include <unistd.h>

@implementation LoopUIMetalOwner

- (instancetype)init
{
    self = [super init];
    if (self)
    {
        GpuTimeMs.store(0.0f, std::memory_order_relaxed);
        self.FrameSemaphore = dispatch_semaphore_create(Renderer::c_maxFramesInFlight);
        self.RegisteredFontData = [NSMutableArray array];
    }
    return self;
}

@end

namespace Renderer
{
    // The draw list holds a reference for as long as it names a texture, so a page
    // freed mid-frame cannot be sampled.
    namespace Backend
    {
        TextureHandle RetainTexture(TextureHandle texture) { return g_rendererState ? MetalRetainObject(MetalObject(texture)) : texture; }

        void ReleaseTexture(TextureHandle* retained)
        {
            if (g_rendererState) MetalReleaseObject(retained);
            else if (retained) *retained = nullptr;
        }
    }

    namespace
    {
        void FailMetal(const char* operation, NSError* error = nil)
        {
            const char* detail = error.localizedDescription.UTF8String;
            Log::Error("Metal renderer: %s failed%s%s", operation, detail ? ": " : "", detail ? detail : "");
            S_FAIL(S("Metal renderer initialization failed"));
        }

        id<MTLFunction> LoadFunction(NSString* name)
        {
            id<MTLFunction> function = [MetalOwner().Library newFunctionWithName:name];
            if (!function)
            {
                Log::Error("Metal renderer: function '%s' is missing from LoopUI.metallib", name.UTF8String);
                S_FAIL(S("Metal shader function missing"));
            }
            return function;
        }

        enum class BoundPipeline : u8
        {
            None,
            Quad,
            Path,
        };

        MTLVertexDescriptor* VertexLayout(BoundPipeline pipeline)
        {
            MTLVertexDescriptor* layout = [MTLVertexDescriptor vertexDescriptor];
            auto attribute = [&](u32 index, MTLVertexFormat format, size_t offset, u32 buffer)
            {
                layout.attributes[index].format = format;
                layout.attributes[index].offset = offset;
                layout.attributes[index].bufferIndex = buffer;
            };
            if (pipeline == BoundPipeline::Path)
            {
                layout.layouts[LoopUIBufferIndexPathVertices].stride = sizeof(LoopUIPathVertex);
                attribute(0, MTLVertexFormatFloat2, offsetof(LoopUIPathVertex, X), LoopUIBufferIndexPathVertices);
                attribute(1, MTLVertexFormatUInt, offsetof(LoopUIPathVertex, Color), LoopUIBufferIndexPathVertices);
                attribute(2, MTLVertexFormatUInt, offsetof(LoopUIPathVertex, ClipIndex), LoopUIBufferIndexPathVertices);
            }
            else
            {
                layout.layouts[LoopUIBufferIndexQuadVertices].stride = sizeof(LoopUIQuadVertex);
                layout.layouts[LoopUIBufferIndexInstances].stride = sizeof(LoopUIDrawInstance);
                layout.layouts[LoopUIBufferIndexInstances].stepFunction = MTLVertexStepFunctionPerInstance;
                attribute(0, MTLVertexFormatFloat2, 0, LoopUIBufferIndexQuadVertices);
                attribute(1, MTLVertexFormatFloat2, offsetof(LoopUIDrawInstance, PosX), LoopUIBufferIndexInstances);
                attribute(2, MTLVertexFormatFloat2, offsetof(LoopUIDrawInstance, SizeW), LoopUIBufferIndexInstances);
                attribute(3, MTLVertexFormatFloat2, offsetof(LoopUIDrawInstance, TexX), LoopUIBufferIndexInstances);
                attribute(4, MTLVertexFormatFloat2, offsetof(LoopUIDrawInstance, TexW), LoopUIBufferIndexInstances);
                attribute(5, MTLVertexFormatUInt, offsetof(LoopUIDrawInstance, Color), LoopUIBufferIndexInstances);
                attribute(6, MTLVertexFormatUInt, offsetof(LoopUIDrawInstance, Color2), LoopUIBufferIndexInstances);
                attribute(7, MTLVertexFormatFloat4, offsetof(LoopUIDrawInstance, CornerRadii), LoopUIBufferIndexInstances);
                attribute(8, MTLVertexFormatFloat, offsetof(LoopUIDrawInstance, BorderThickness), LoopUIBufferIndexInstances);
                attribute(9, MTLVertexFormatUInt, offsetof(LoopUIDrawInstance, Flags), LoopUIBufferIndexInstances);
                attribute(10, MTLVertexFormatUInt, offsetof(LoopUIDrawInstance, ClipIndex), LoopUIBufferIndexInstances);
            }
            return layout;
        }

        id<MTLRenderPipelineState> CreateRenderPipeline(BoundPipeline pipelineKind)
        {
            const bool path = pipelineKind == BoundPipeline::Path;
            NSString* label = path ? @"LoopUI paths" : @"LoopUI quads";
            LoopUIMetalOwner* owner = MetalOwner();
            MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
            descriptor.label = label;
            descriptor.vertexFunction = LoadFunction(path ? @"loopui_path_vertex" : @"loopui_quad_vertex");
            descriptor.fragmentFunction = LoadFunction(path ? @"loopui_path_fragment" : @"loopui_quad_fragment");
            descriptor.vertexDescriptor = VertexLayout(pipelineKind);
            descriptor.rasterSampleCount = 1;
            MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
            color.pixelFormat = MTLPixelFormatBGRA8Unorm;
            color.blendingEnabled = YES;
            color.rgbBlendOperation = MTLBlendOperationAdd;
            color.alphaBlendOperation = MTLBlendOperationAdd;
            color.sourceRGBBlendFactor = MTLBlendFactorOne;
            color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            color.sourceAlphaBlendFactor = MTLBlendFactorOne;
            color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;

            NSError* error = nil;
            id<MTLRenderPipelineState> pipeline = [owner.Device newRenderPipelineStateWithDescriptor:descriptor error:&error];
            if (!pipeline) FailMetal(label.UTF8String, error);
            return pipeline;
        }

        id<MTLSamplerState> CreateSampler(MTLSamplerMinMagFilter filter, MTLSamplerAddressMode addressMode, bool mipmapped)
        {
            MTLSamplerDescriptor* descriptor = [[MTLSamplerDescriptor alloc] init];
            descriptor.minFilter = filter;
            descriptor.magFilter = filter;
            descriptor.mipFilter = mipmapped ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNotMipmapped;
            descriptor.sAddressMode = addressMode;
            descriptor.tAddressMode = addressMode;
            descriptor.rAddressMode = addressMode;
            descriptor.normalizedCoordinates = YES;
            return [MetalOwner().Device newSamplerStateWithDescriptor:descriptor];
        }

        id<MTLTexture> CreateTexture(MTLPixelFormat format, u32 width, u32 height, MTLTextureUsage usage, MTLStorageMode storageMode)
        {
            MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                                  width:width
                                                                                                 height:height
                                                                                              mipmapped:NO];
            descriptor.usage = usage;
            descriptor.storageMode = storageMode;
            id<MTLTexture> texture = [MetalOwner().Device newTextureWithDescriptor:descriptor];
            if (!texture) FailMetal("texture allocation");
            return texture;
        }

        void ReleaseSurfaceSlot(SurfaceSlot* slot)
        {
            MetalReleaseObject(&slot->Texture);
            if (slot->Surface)
            {
                CFRelease((IOSurfaceRef)slot->Surface);
                slot->Surface = nullptr;
            }
            slot->Width = 0;
            slot->Height = 0;
            SAtomicStore(&slot->GpuBusy, 0);
        }

        bool EnsureSurfaceSlot(SurfaceSlot* slot, u32 width, u32 height)
        {
            if (slot->Surface && slot->Texture && slot->Width == width && slot->Height == height) return true;

            ReleaseSurfaceSlot(slot);

            NSDictionary* properties = @{
                (__bridge NSString*)kIOSurfaceWidth : @(width),
                (__bridge NSString*)kIOSurfaceHeight : @(height),
                (__bridge NSString*)kIOSurfaceBytesPerElement : @(4u),
                (__bridge NSString*)kIOSurfacePixelFormat : @((u32)'BGRA'),
            };
            IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
            if (!surface) return false;
            IOSurfaceSetValue(surface, kIOSurfaceColorSpace, kCGColorSpaceSRGB);

            MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                                  width:width
                                                                                                 height:height
                                                                                              mipmapped:NO];
            descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModeShared;
            id<MTLTexture> texture = [MetalOwner().Device newTextureWithDescriptor:descriptor iosurface:surface plane:0];
            if (!texture)
            {
                CFRelease(surface);
                return false;
            }
            texture.label = @"LoopUI IOSurface target";
            slot->Surface = surface;
            slot->Texture = MetalRetainObject(texture);
            slot->Width = width;
            slot->Height = height;
            return true;
        }

        u32 AcquireSurfaceSlot(Target* target, u32 width, u32 height)
        {
            auto FindFree = [&](bool requireNotInUse) -> u32
            {
                for (u32 offset = 0; offset < c_surfaceRingCount; ++offset)
                {
                    const u32 index = (target->NextSurfaceIndex + offset) % c_surfaceRingCount;
                    SurfaceSlot& slot = target->Surfaces[index];
                    if (SAtomicLoad(&slot.GpuBusy) != 0) continue;
                    if (requireNotInUse && slot.Surface && IOSurfaceIsInUse((IOSurfaceRef)slot.Surface)) continue;
                    return index;
                }
                return UINT32_MAX;
            };

            u32 chosen = FindFree(true);
            if (chosen == UINT32_MAX)
            {
                const u64 waitDeadline = Time::GetHighResTicks() + Time::GetHighResTickFrequency() / 50;
                while (chosen == UINT32_MAX && Time::GetHighResTicks() < waitDeadline)
                {
                    usleep(500);
                    chosen = FindFree(true);
                }
                if (chosen == UINT32_MAX) chosen = FindFree(false);
            }
            if (chosen == UINT32_MAX) return UINT32_MAX;

            SurfaceSlot& slot = target->Surfaces[chosen];
            if (!EnsureSurfaceSlot(&slot, width, height)) return UINT32_MAX;
            SAtomicStore(&slot.GpuBusy, 1);
            target->NextSurfaceIndex = (chosen + 1) % c_surfaceRingCount;
            target->ActiveSurfaceIndex = chosen;
            return chosen;
        }

        void DrainFramesInFlight()
        {
            LoopUIMetalOwner* owner = MetalOwner();
            if (!owner) return;
            if (g_rendererState->FrameSemaphoreAcquired)
            {
                dispatch_semaphore_signal(owner.FrameSemaphore);
                g_rendererState->FrameSemaphoreAcquired = false;
            }
            for (u32 index = 0; index < c_maxFramesInFlight; ++index)
                dispatch_semaphore_wait(owner.FrameSemaphore, DISPATCH_TIME_FOREVER);
            for (u32 index = 0; index < c_maxFramesInFlight; ++index)
                dispatch_semaphore_signal(owner.FrameSemaphore);
        }

        Target* AllocateTarget(void* nativeWindow)
        {
            S_FAIL_IF(!g_rendererState, S("Render targets need a process initialized with graphics"));
            for (Target& target : g_rendererState->Targets)
            {
                if (target.InUse) continue;
                target = {};
                target.InUse = true;
                target.NativeWindow = nativeWindow;
                target.ActiveSurfaceIndex = UINT32_MAX;
                return &target;
            }
            S_FAIL(S("Metal renderer ran out of render targets"));
        }

        void ReleaseTarget(Target* target)
        {
            for (SurfaceSlot& slot : target->Surfaces) ReleaseSurfaceSlot(&slot);
            MetalReleaseObject(&target->TextureHandle);
            *target = {};
        }

        void EnsureInstanceBufferCapacity(u32 requiredCount)
        {
            if (requiredCount == 0) requiredCount = 1;
            LoopUIMetalOwner* owner = MetalOwner();
            const u32 slot = g_rendererState->FrameResourceIndex;
            u32& capacity = g_rendererState->InstanceBufferCapacity[slot];
            bool& shrinkPending = g_rendererState->InstanceShrinkPending[slot];
            id<MTLBuffer> buffer = owner->InstanceBuffers[slot];
            ResizeAction action = ShouldResize1D(capacity, requiredCount, buffer != nil, shrinkPending);
            shrinkPending = false;
            if (action == ResizeAction::None)
            {
                owner.InstanceBuffer = buffer;
                return;
            }

            capacity = action == ResizeAction::Shrink ? ShrinkCapacity(requiredCount, c_initialDrawInstanceCapacity)
                                                      : GrowBufferCapacity(capacity, c_initialDrawInstanceCapacity, requiredCount);
            buffer = [owner.Device newBufferWithLength:capacity * sizeof(DrawInstance) options:MTLResourceStorageModeShared];
            if (!buffer) FailMetal("instance buffer allocation");
            buffer.label = @"LoopUI quad instances";
            owner->InstanceBuffers[slot] = buffer;
            owner.InstanceBuffer = buffer;
        }

        void EnsureClipBufferCapacity(u32 requiredCount)
        {
            if (requiredCount == 0) requiredCount = 1;
            LoopUIMetalOwner* owner = MetalOwner();
            const u32 slot = g_rendererState->FrameResourceIndex;
            u32& capacity = g_rendererState->ClipBufferCapacity[slot];
            bool& shrinkPending = g_rendererState->ClipShrinkPending[slot];
            id<MTLBuffer> buffer = owner->ClipBuffers[slot];
            ResizeAction action = ShouldResize1D(capacity, requiredCount, buffer != nil, shrinkPending);
            shrinkPending = false;
            if (action == ResizeAction::None)
            {
                owner.ClipBuffer = buffer;
                return;
            }

            capacity = action == ResizeAction::Shrink ? ShrinkCapacity(requiredCount, c_initialClipCapacity)
                                                      : GrowBufferCapacity(capacity, c_initialClipCapacity, requiredCount);
            buffer = [owner.Device newBufferWithLength:capacity * sizeof(ClipData) options:MTLResourceStorageModeShared];
            if (!buffer) FailMetal("clip buffer allocation");
            buffer.label = @"LoopUI clips";
            owner->ClipBuffers[slot] = buffer;
            owner.ClipBuffer = buffer;
        }

        void EnsurePathBufferCapacity(u32 requiredVertexCount, u32 requiredIndexCount)
        {
            LoopUIMetalOwner* owner = MetalOwner();
            const u32 slot = g_rendererState->FrameResourceIndex;
            u32& vertexCapacity = g_rendererState->PathVertexBufferCapacity[slot];
            u32& indexCapacity = g_rendererState->PathIndexBufferCapacity[slot];
            bool& vertexShrinkPending = g_rendererState->PathVertexShrinkPending[slot];
            bool& indexShrinkPending = g_rendererState->PathIndexShrinkPending[slot];
            id<MTLBuffer> vertexBuffer = owner->PathVertexBuffers[slot];
            id<MTLBuffer> indexBuffer = owner->PathIndexBuffers[slot];
            ResizeAction vertexAction = ShouldResize1D(vertexCapacity, requiredVertexCount, vertexBuffer != nil, vertexShrinkPending);
            vertexShrinkPending = false;
            if (vertexAction != ResizeAction::None)
            {
                vertexCapacity = vertexAction == ResizeAction::Shrink
                                     ? ShrinkCapacity(requiredVertexCount, c_initialPathVertexCapacity)
                                     : GrowBufferCapacity(vertexCapacity, c_initialPathVertexCapacity, requiredVertexCount);
                vertexBuffer = [owner.Device newBufferWithLength:vertexCapacity * sizeof(PathInternal::MeshVertex)
                                                         options:MTLResourceStorageModeShared];
                if (!vertexBuffer) FailMetal("path vertex buffer allocation");
                vertexBuffer.label = @"LoopUI path vertices";
                owner->PathVertexBuffers[slot] = vertexBuffer;
            }
            owner.PathVertexBuffer = vertexBuffer;

            ResizeAction indexAction = ShouldResize1D(indexCapacity, requiredIndexCount, indexBuffer != nil, indexShrinkPending);
            indexShrinkPending = false;
            if (indexAction != ResizeAction::None)
            {
                indexCapacity = indexAction == ResizeAction::Shrink
                                    ? ShrinkCapacity(requiredIndexCount, c_initialPathIndexCapacity)
                                    : GrowBufferCapacity(indexCapacity, c_initialPathIndexCapacity, requiredIndexCount);
                indexBuffer = [owner.Device newBufferWithLength:indexCapacity * sizeof(u32) options:MTLResourceStorageModeShared];
                if (!indexBuffer) FailMetal("path index buffer allocation");
                indexBuffer.label = @"LoopUI path indices";
                owner->PathIndexBuffers[slot] = indexBuffer;
            }
            owner.PathIndexBuffer = indexBuffer;
        }

        id<MTLTexture> EnsureTargetTexture(Target* target, u32 width, u32 height)
        {
            id<MTLTexture> texture = MetalObject(target->TextureHandle);
            if (texture && texture.width == width && texture.height == height) return texture;

            MetalReleaseObject(&target->TextureHandle);
            texture = CreateTexture(MTLPixelFormatBGRA8Unorm, width, height, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
                MTLStorageModePrivate);
            texture.label = @"LoopUI texture target";
            target->TextureHandle = MetalRetainObject(texture);
            return texture;
        }

        void ApplyShrinkSignals()
        {
            if (!g_frameState->ShrinkTriggered && !g_frameState->ShrinkReset) return;

            RendererState* state = g_rendererState;
            const bool pending = g_frameState->ShrinkTriggered;
            for (u32 slot = 0; slot < c_maxFramesInFlight; ++slot)
            {
                state->InstanceShrinkPending[slot] = pending;
                state->ClipShrinkPending[slot] = pending;
                state->PathVertexShrinkPending[slot] = pending;
                state->PathIndexShrinkPending[slot] = pending;
            }
            state->MaterialFullShrinkPending = pending;
            state->MaterialDownShrinkPending = pending;
        }

        void FinishFrame(LoopUIMetalOwner* owner)
        {
            ReleaseRetainedTextures();
            owner.RenderEncoder = nil;
            owner.CommandBuffer = nil;
            owner.Target = nil;
            SArena_Reset(g_frameState->PathScratchArena);
            if (g_rendererState->CurrentTarget) g_rendererState->CurrentTarget->ActiveSurfaceIndex = UINT32_MAX;
            g_rendererState->CurrentTarget = nullptr;
            g_rendererState->FrameWorkStartTick = 0;
            g_rendererState->FrameActive = false;
        }

        f32 EstimatedWorkMs() { return g_rendererState ? g_rendererState->SmoothedWorkMs : 0.0f; }

        void RecordFrameWorkMs(f32 workMs)
        {
            if (!g_rendererState || !isfinite(workMs) || workMs < 0.0f) return;
            f32& estimate = g_rendererState->SmoothedWorkMs;
            if (estimate <= 0.0f) estimate = workMs;
            else estimate += (workMs - estimate) * (workMs > estimate ? 0.5f : 0.08f);
        }

        void EnsureNoiseTexture()
        {
            LoopUIMetalOwner* owner = MetalOwner();
            if (owner.NoiseTexture) return;

            u8 noise[c_noiseTextureDimension * c_noiseTextureDimension];
            FillNoiseTexture(noise, c_noiseTextureDimension);

            owner.NoiseTexture = CreateTexture(MTLPixelFormatR8Unorm, c_noiseTextureDimension, c_noiseTextureDimension,
                MTLTextureUsageShaderRead, MTLStorageModeShared);
            [owner.NoiseTexture replaceRegion:MTLRegionMake2D(0, 0, c_noiseTextureDimension, c_noiseTextureDimension)
                                  mipmapLevel:0
                                    withBytes:noise
                                  bytesPerRow:c_noiseTextureDimension];
        }
    }

    void MetalEnsureCorePipeline()
    {
        LoopUIMetalOwner* owner = MetalOwner();
        if (owner.QuadPipeline) return;

        owner.QuadPipeline = CreateRenderPipeline(BoundPipeline::Quad);

        const LoopUIQuadVertex quadVertices[4] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
        const u16 quadIndices[6] = { 0, 1, 2, 0, 2, 3 };
        owner.QuadVertexBuffer = [owner.Device newBufferWithBytes:quadVertices
                                                           length:sizeof(quadVertices)
                                                          options:MTLResourceStorageModeShared];
        owner.QuadIndexBuffer = [owner.Device newBufferWithBytes:quadIndices
                                                          length:sizeof(quadIndices)
                                                         options:MTLResourceStorageModeShared];
        if (!owner.QuadVertexBuffer || !owner.QuadIndexBuffer)
        {
            FailMetal("static quad buffer allocation");
        }

        owner.PointClampSampler = CreateSampler(MTLSamplerMinMagFilterNearest, MTLSamplerAddressModeClampToEdge, false);
        owner.LinearClampSampler = CreateSampler(MTLSamplerMinMagFilterLinear, MTLSamplerAddressModeClampToEdge, true);
        owner.PointRepeatSampler = CreateSampler(MTLSamplerMinMagFilterNearest, MTLSamplerAddressModeRepeat, false);

        owner.WhiteTexture = CreateTexture(MTLPixelFormatBGRA8Unorm, 1, 1, MTLTextureUsageShaderRead, MTLStorageModeShared);
        const u32 white = 0xFFFFFFFFu;
        [owner.WhiteTexture replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&white bytesPerRow:sizeof(white)];

        EnsureInstanceBufferCapacity(c_initialDrawInstanceCapacity);
        EnsureClipBufferCapacity(c_initialClipCapacity);
    }

    id<MTLRenderCommandEncoder> MetalEnsureRenderEncoder(bool loadExistingColor)
    {
        LoopUIMetalOwner* owner = MetalOwner();
        if (owner.RenderEncoder) return owner.RenderEncoder;
        if (!owner.CommandBuffer || !owner.Target) return nil;

        MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.colorAttachments[0].texture = owner.Target;
        const bool loadColor = loadExistingColor || g_rendererState->RenderPassStarted;
        descriptor.colorAttachments[0].loadAction = loadColor ? MTLLoadActionLoad : MTLLoadActionClear;
        descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;

        if (!loadColor)
        {
            const Color clear = g_rendererState->CurrentClearColor;
            descriptor.colorAttachments[0].clearColor =
                MTLClearColorMake((f64)clear.R / 255.0, (f64)clear.G / 255.0, (f64)clear.B / 255.0, 1.0);
        }

        owner.RenderEncoder = [owner.CommandBuffer renderCommandEncoderWithDescriptor:descriptor];
        owner.RenderEncoder.label = @"LoopUI ordered UI passes";
        if (!owner.RenderEncoder) FailMetal("render command encoder creation");

        const MTLViewport viewport = {
            0.0,
            0.0,
            (f64)g_frameState->CurrentFrameSize.Width,
            (f64)g_frameState->CurrentFrameSize.Height,
            0.0,
            1.0,
        };
        [owner.RenderEncoder setViewport:viewport];
        [owner.RenderEncoder setCullMode:MTLCullModeNone];
        [owner.RenderEncoder setFrontFacingWinding:MTLWindingCounterClockwise];
        g_rendererState->RenderPassStarted = true;
        return owner.RenderEncoder;
    }

    void MetalEndRenderEncoder()
    {
        LoopUIMetalOwner* owner = MetalOwner();
        if (!owner.RenderEncoder) return;
        [owner.RenderEncoder endEncoding];
        owner.RenderEncoder = nil;
    }

    void Initialize(SArena* permanentArena)
    {
        @autoreleasepool
        {
            S_FAIL_IF(!permanentArena);
            g_rendererState = SArena_Push<RendererState>(permanentArena);
            Internal::InitializeFrameState(permanentArena);

            LoopUIMetalOwner* owner = [[LoopUIMetalOwner alloc] init];
            owner.Device = MTLCreateSystemDefaultDevice();
            if (!owner.Device) FailMetal("MTLCreateSystemDefaultDevice");

            owner.CommandQueue = [owner.Device newCommandQueue];
            if (!owner.CommandQueue) FailMetal("command queue creation");
            owner.CommandQueue.label = @"LoopUI render queue";

            NSError* libraryError = nil;
            NSURL* libraryURL = [[NSBundle mainBundle] URLForResource:@"LoopUI" withExtension:@"metallib"];
            if (libraryURL)
            {
                owner.Library = [owner.Device newLibraryWithURL:libraryURL error:&libraryError];
            }
            else
            {
                dispatch_data_t data =
                    dispatch_data_create(g_loopui_metallib, sizeof(g_loopui_metallib), nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
                owner.Library = [owner.Device newLibraryWithData:data error:&libraryError];
            }
            if (!owner.Library) FailMetal("offline LoopUI.metallib load", libraryError);
            owner.Library.label = @"LoopUI offline shaders";

            g_rendererState->OwnerHandle = MetalRetainObject(owner);
            MetalEnsureCorePipeline();
            InitializeTextResources(permanentArena);
            InitializeImageResources(permanentArena);
        }
    }

    void Shutdown()
    {
        @autoreleasepool
        {
            if (!g_rendererState) return;

            if (g_rendererState->FrameActive) CancelFrame();

            LoopUIMetalOwner* owner = MetalOwner();
            DrainFramesInFlight();

            ReleaseRetainedTextures();
            ReleaseTextResources();
            ReleaseImageResources();
            MaterialReleaseResources();
            for (Target& target : g_rendererState->Targets) ReleaseTarget(&target);

            owner.RenderEncoder = nil;
            owner.CommandBuffer = nil;
            owner.Target = nil;
            owner.PathPipeline = nil;
            owner.QuadPipeline = nil;
            owner.QuadVertexBuffer = nil;
            owner.QuadIndexBuffer = nil;
            owner.InstanceBuffer = nil;
            owner.ClipBuffer = nil;
            owner.PathVertexBuffer = nil;
            owner.PathIndexBuffer = nil;
            owner.WhiteTexture = nil;
            owner.NoiseTexture = nil;
            owner.PointClampSampler = nil;
            owner.LinearClampSampler = nil;
            owner.PointRepeatSampler = nil;
            owner.Library = nil;
            owner.CommandQueue = nil;
            owner.Device = nil;

            Internal::ShutdownFrameState();
            MetalReleaseObject(&g_rendererState->OwnerHandle);
            g_rendererState = nullptr;
        }
    }

    Target* CreateWindowTarget(Windowing::Handle window)
    {
        S_FAIL_IF(!window.IsValid(), S("A window target needs a window"));
        return AllocateTarget(window.Value);
    }

    Target* CreateTextureTarget() { return AllocateTarget(nullptr); }

    void DestroyTarget(Target* target)
    {
        if (!target) return;
        @autoreleasepool
        {
            S_FAIL_IF(g_rendererState->CurrentTarget == target, S("A render target cannot be destroyed while it records a frame"));
            if (target->NativeWindow) DrainFramesInFlight();
            ReleaseTarget(target);
        }
    }

    void WaitForTarget(Target* target)
    {
        if (!g_rendererState || !target || !target->InUse || !target->NativeWindow || g_rendererState->FrameSemaphoreAcquired) return;
        Windowing::Internal::WaitForDisplayPacing(EstimatedWorkMs());
        dispatch_semaphore_wait(MetalOwner().FrameSemaphore, DISPATCH_TIME_FOREVER);
        g_rendererState->FrameSemaphoreAcquired = true;
    }

    void BeginFrame(Target* target, Size32 size, f32 scale, Color clearColor)
    {
        @autoreleasepool
        {
            S_FAIL_IF(!target || !target->InUse, S("A frame needs a render target"));
            S_FAIL_IF(g_rendererState->FrameActive, S("A frame is already being recorded"));
            g_frameState->DpiScale = scale > 0.0f ? scale : 1.0f;
            g_rendererState->WaitMs = 0.0f;

            g_rendererState->CurrentClearColor = clearColor;
            g_rendererState->RenderPassStarted = false;
            target->HasCompletedFrame = false;
            target->ActiveSurfaceIndex = UINT32_MAX;

            Internal::BeginRecording(size);
            if (size.Width == 0 || size.Height == 0)
            {
                return;
            }

            const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
            LoopUIMetalOwner* owner = MetalOwner();
            if (g_rendererState->FrameSemaphoreAcquired)
            {
                g_rendererState->FrameSemaphoreAcquired = false;
            }
            else
            {
                const u64 waitStart = Time::GetHighResTicks();
                if (target->NativeWindow) Windowing::Internal::WaitForDisplayPacing(EstimatedWorkMs());
                dispatch_semaphore_wait(owner.FrameSemaphore, DISPATCH_TIME_FOREVER);
                g_rendererState->WaitMs = (f32)((f64)(Time::GetHighResTicks() - waitStart) * ticksToMs);
            }

            if (target->NativeWindow)
            {
                const u64 waitStart = Time::GetHighResTicks();
                const u32 slotIndex = AcquireSurfaceSlot(target, size.Width, size.Height);
                g_rendererState->WaitMs += (f32)((f64)(Time::GetHighResTicks() - waitStart) * ticksToMs);
                if (slotIndex == UINT32_MAX)
                {
                    dispatch_semaphore_signal(owner.FrameSemaphore);
                    return;
                }
                owner.Target = MetalObject(target->Surfaces[slotIndex].Texture);
                target->Width = size.Width;
                target->Height = size.Height;
            }
            else
            {
                owner.Target = EnsureTargetTexture(target, size.Width, size.Height);
                target->Width = size.Width;
                target->Height = size.Height;
            }

            MTLCommandBufferDescriptor* commandDescriptor = [[MTLCommandBufferDescriptor alloc] init];
            commandDescriptor.retainedReferences = YES;
            owner.CommandBuffer = [owner.CommandQueue commandBufferWithDescriptor:commandDescriptor];
            if (!owner.CommandBuffer)
            {
                if (target->ActiveSurfaceIndex < c_surfaceRingCount)
                {
                    SAtomicStore(&target->Surfaces[target->ActiveSurfaceIndex].GpuBusy, 0);
                    target->ActiveSurfaceIndex = UINT32_MAX;
                }
                owner.Target = nil;
                dispatch_semaphore_signal(owner.FrameSemaphore);
                return;
            }
            owner.CommandBuffer.label = @"LoopUI frame";

            ApplyShrinkSignals();
            PrepareTextFrame();
            CollectReleasedImageResources();

            g_rendererState->FrameResourceIndex = (u32)(g_rendererState->SubmittedFrameCount % c_maxFramesInFlight);
            g_rendererState->CurrentTarget = target;
            g_rendererState->FrameWorkStartTick = target->NativeWindow ? Time::GetHighResTicks() : 0;
            g_rendererState->FrameActive = true;
        }
    }

    bool EndFrame()
    {
        @autoreleasepool
        {
            if (!g_rendererState || !g_rendererState->FrameActive)
            {
                Internal::DiscardRecordedFrame();
                return true;
            }
            LoopUIMetalOwner* owner = MetalOwner();

            GlyphAtlas::EndFrame();
            const bool hadUploads = owner.UploadEncoder != nil;
            if (owner.UploadEncoder)
            {
                [owner.UploadEncoder endEncoding];
                owner.UploadEncoder = nil;
            }

            const Size32 size = g_frameState->CurrentFrameSize;
            id<MTLCommandBuffer> commandBuffer = owner.CommandBuffer;
            Target* target = g_rendererState->CurrentTarget;
            dispatch_semaphore_t semaphore = owner.FrameSemaphore;
            const Windowing::Handle window = { target->NativeWindow };
            const bool isWindowTarget = window.IsValid() && target->ActiveSurfaceIndex < c_surfaceRingCount;
            SurfaceSlot* activeSlot = isWindowTarget ? &target->Surfaces[target->ActiveSurfaceIndex] : nullptr;
            const Windowing::Internal::ResizeSync resizeSync =
                isWindowTarget ? Windowing::Internal::CheckResizeSync(window, size) : Windowing::Internal::ResizeSync::None;

            if (resizeSync == Windowing::Internal::ResizeSync::Stale)
            {
                if (hadUploads)
                {
                    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer>) {
                        if (activeSlot) SAtomicStore(&activeSlot->GpuBusy, 0);
                        dispatch_semaphore_signal(semaphore);
                    }];
                    [commandBuffer commit];
                    g_rendererState->SubmittedFrameCount++;
                }
                else
                {
                    if (activeSlot) SAtomicStore(&activeSlot->GpuBusy, 0);
                    dispatch_semaphore_signal(semaphore);
                }

                FinishFrame(owner);
                return true;
            }

            CountFrameDraws();
            SubmitFramePasses(size.Width, size.Height);
            if (!g_rendererState->RenderPassStarted) MetalEnsureRenderEncoder(false);
            MetalEndRenderEncoder();

            const Color clearColor = g_rendererState->CurrentClearColor;
            if (resizeSync == Windowing::Internal::ResizeSync::Matching && activeSlot)
            {
                [commandBuffer commit];
                [commandBuffer waitUntilCompleted];
                const CFTimeInterval start = commandBuffer.GPUStartTime;
                const CFTimeInterval end = commandBuffer.GPUEndTime;
                if (end > start && start > 0.0)
                {
                    owner->GpuTimeMs.store((float)((end - start) * 1000.0), std::memory_order_relaxed);
                }
                IOSurfaceRef surface = (IOSurfaceRef)activeSlot->Surface;
                if (commandBuffer.status == MTLCommandBufferStatusCompleted && surface)
                {
                    if (!Windowing::Internal::PresentResizeSurface(window, surface, size, clearColor))
                    {
                        Windowing::Internal::PresentSurface(window, surface, size, clearColor);
                    }
                }
                SAtomicStore(&activeSlot->GpuBusy, 0);
                dispatch_semaphore_signal(semaphore);
            }
            else
            {
                __weak LoopUIMetalOwner* weakOwner = owner;
                IOSurfaceRef retainedSurface =
                    activeSlot && activeSlot->Surface ? (IOSurfaceRef)CFRetain((IOSurfaceRef)activeSlot->Surface) : nullptr;
                [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
                    LoopUIMetalOwner* strongOwner = weakOwner;
                    const CFTimeInterval start = completed.GPUStartTime;
                    const CFTimeInterval end = completed.GPUEndTime;
                    if (strongOwner && end > start && start > 0.0)
                    {
                        strongOwner->GpuTimeMs.store((float)((end - start) * 1000.0), std::memory_order_relaxed);
                    }
                    if (retainedSurface)
                    {
                        if (completed.status == MTLCommandBufferStatusCompleted)
                        {
                            Windowing::Internal::PresentSurface(window, retainedSurface, size, clearColor);
                        }
                        CFRelease(retainedSurface);
                    }
                    if (activeSlot) SAtomicStore(&activeSlot->GpuBusy, 0);
                    dispatch_semaphore_signal(semaphore);
                }];
                [commandBuffer commit];
            }
            if (target->NativeWindow && g_rendererState->FrameWorkStartTick != 0)
            {
                const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
                const f32 cpuMs = (f32)((f64)(Time::GetHighResTicks() - g_rendererState->FrameWorkStartTick) * ticksToMs);
                RecordFrameWorkMs(cpuMs + owner->GpuTimeMs.load(std::memory_order_relaxed));
                Windowing::Internal::NoteFrameCommitted();
            }
            g_rendererState->SubmittedFrameCount++;
            target->HasCompletedFrame = !target->NativeWindow;
            FinishFrame(owner);
            return true;
        }
    }

    void CancelFrame()
    {
        @autoreleasepool
        {
            if (!g_rendererState || !g_rendererState->FrameActive)
            {
                Internal::DiscardRecordedFrame();
                return;
            }
            LoopUIMetalOwner* owner = MetalOwner();

            GlyphAtlas::EndFrame();
            if (owner.UploadEncoder)
            {
                [owner.UploadEncoder endEncoding];
                owner.UploadEncoder = nil;
            }
            if (owner.RenderEncoder) [owner.RenderEncoder endEncoding];
            Target* target = g_rendererState->CurrentTarget;
            if (target && target->ActiveSurfaceIndex < c_surfaceRingCount)
            {
                SAtomicStore(&target->Surfaces[target->ActiveSurfaceIndex].GpuBusy, 0);
            }
            dispatch_semaphore_signal(owner.FrameSemaphore);
            FinishFrame(owner);
        }
    }

    FrameTimings GetFrameTimings()
    {
        LoopUIMetalOwner* owner = MetalOwner();
        FrameTimings timings = {};
        timings.GpuMs = owner ? owner->GpuTimeMs.load(std::memory_order_relaxed) : 0.0f;
        timings.WaitMs = g_rendererState ? g_rendererState->WaitMs : 0.0f;
        return timings;
    }

    void SetGpuTimingEnabled(bool) {}

    Image::Pixels ReadTarget(Target* target, Rect32 region, SArena* arena)
    {
        @autoreleasepool
        {
            Image::Pixels result = {};
            S_FAIL_IF(g_rendererState->FrameActive, S("A render target is read between frames"));
            id<MTLTexture> texture = MetalObject(target->TextureHandle);
            if (!texture || !target->HasCompletedFrame || !arena) return result;
            LoopUIMetalOwner* owner = MetalOwner();

            const i32 frameWidth = (i32)target->Width;
            const i32 frameHeight = (i32)target->Height;
            const i32 left = region.Left > 0 ? region.Left : 0;
            const i32 top = region.Top > 0 ? region.Top : 0;
            const i32 right = region.Right < frameWidth ? region.Right : frameWidth;
            const i32 bottom = region.Bottom < frameHeight ? region.Bottom : frameHeight;
            if (right <= left || bottom <= top) return result;
            const u32 width = (u32)(right - left);
            const u32 height = (u32)(bottom - top);
            const u32 stride = width * 4;

            id<MTLBuffer> readback = [owner.Device newBufferWithLength:(NSUInteger)stride * height options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> commandBuffer = [owner.CommandQueue commandBuffer];
            if (!readback || !commandBuffer) return result;
            id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
            [blit copyFromTexture:texture
                             sourceSlice:0
                             sourceLevel:0
                            sourceOrigin:MTLOriginMake((NSUInteger)left, (NSUInteger)top, 0)
                              sourceSize:MTLSizeMake(width, height, 1)
                                toBuffer:readback
                       destinationOffset:0
                  destinationBytesPerRow:stride
                destinationBytesPerImage:(NSUInteger)stride * height];
            [blit endEncoding];
            [commandBuffer commit];
            [commandBuffer waitUntilCompleted];
            if (commandBuffer.status != MTLCommandBufferStatusCompleted) return result;

            result = Image::Internal::CopyToArena(arena, { width, height, stride, readback.contents });
            return result;
        }
    }

    void InvalidateTextRenderingParameters()
    {
        if (g_rendererState) GlyphAtlas::OnRasterizationParamsChanged();
    }

    void SubmitFramePasses(u32 viewportWidth, u32 viewportHeight)
    {
        const DrawList& drawList = g_frameState->DrawList;
        if (drawList.Commands.Count == 0) return;

        LoopUIMetalOwner* owner = MetalOwner();
        MetalEnsureCorePipeline();
        EnsureInstanceBufferCapacity(drawList.Instances.Count);
        EnsureClipBufferCapacity(drawList.Clips.Count);
        if (drawList.Instances.Count > 0)
        {
            memcpy(owner.InstanceBuffer.contents, drawList.Instances.Data, drawList.Instances.Count * sizeof(DrawInstance));
        }
        memcpy(owner.ClipBuffer.contents, drawList.Clips.Data, drawList.Clips.Count * sizeof(ClipData));

        const bool hasPath = drawList.PathIndices.Count > 0;
        if (hasPath)
        {
            if (!owner.PathPipeline)
            {
                owner.PathPipeline = CreateRenderPipeline(BoundPipeline::Path);
            }
            EnsurePathBufferCapacity(drawList.PathVertices.Count, drawList.PathIndices.Count);
            memcpy(owner.PathVertexBuffer.contents, drawList.PathVertices.Data,
                drawList.PathVertices.Count * sizeof(PathInternal::MeshVertex));
            memcpy(owner.PathIndexBuffer.contents, drawList.PathIndices.Data, drawList.PathIndices.Count * sizeof(u32));
        }

        LoopUIQuadUniforms quadUniforms = {};
        quadUniforms.ViewportW = (f32)viewportWidth;
        quadUniforms.ViewportH = (f32)viewportHeight;
        LoopUIPathUniforms pathUniforms = { (f32)viewportWidth, (f32)viewportHeight, 0.0f, 0.0f };

        id<MTLRenderCommandEncoder> encoder = nil;
        BoundPipeline bound = BoundPipeline::None;
        void* boundTextures[4] = {};

        auto Encoder = [&]() -> id<MTLRenderCommandEncoder>
        {
            id<MTLRenderCommandEncoder> current = MetalEnsureRenderEncoder(g_rendererState->RenderPassStarted);
            if (current == encoder) return current;

            encoder = current;
            bound = BoundPipeline::None;
            [encoder setVertexBuffer:owner.ClipBuffer offset:0 atIndex:LoopUIBufferIndexClips];
            [encoder setFragmentBuffer:owner.ClipBuffer offset:0 atIndex:LoopUIBufferIndexClips];
            const u32 clipBytes = (u32)owner.ClipBuffer.length;
            [encoder setVertexBytes:&clipBytes length:sizeof(clipBytes) atIndex:LoopUIBufferIndexStorageSizes];
            [encoder setFragmentBytes:&clipBytes length:sizeof(clipBytes) atIndex:LoopUIBufferIndexStorageSizes];
            [encoder setFragmentSamplerState:owner.PointClampSampler atIndex:LoopUISamplerIndexPointClamp];
            [encoder setFragmentSamplerState:owner.LinearClampSampler atIndex:LoopUISamplerIndexLinearClamp];
            [encoder setFragmentSamplerState:owner.PointRepeatSampler atIndex:LoopUISamplerIndexPointRepeat];
            [encoder setFragmentSamplerState:owner.LinearClampSampler atIndex:LoopUISamplerIndexImageLinear];
            id<MTLTexture> initialTextures[4] = {
                owner.WhiteTexture,
                owner.MaterialOutputTexture ? owner.MaterialOutputTexture : owner.WhiteTexture,
                owner.NoiseTexture ? owner.NoiseTexture : owner.WhiteTexture,
                owner.WhiteTexture,
            };
            for (u32 slot = 0; slot < 4; ++slot)
            {
                [encoder setFragmentTexture:initialTextures[slot] atIndex:slot];
                boundTextures[slot] = (__bridge void*)initialTextures[slot];
            }
            return encoder;
        };

        auto BindQuadPipeline = [&]() -> id<MTLRenderCommandEncoder>
        {
            id<MTLRenderCommandEncoder> current = Encoder();
            if (bound == BoundPipeline::Quad) return current;
            [current setRenderPipelineState:owner.QuadPipeline];
            [current setVertexBuffer:owner.QuadVertexBuffer offset:0 atIndex:LoopUIBufferIndexQuadVertices];
            [current setVertexBytes:&quadUniforms length:sizeof(quadUniforms) atIndex:LoopUIBufferIndexUniforms];
            bound = BoundPipeline::Quad;
            return current;
        };

        auto BindPathPipeline = [&]() -> id<MTLRenderCommandEncoder>
        {
            id<MTLRenderCommandEncoder> current = Encoder();
            if (bound == BoundPipeline::Path) return current;
            [current setRenderPipelineState:owner.PathPipeline];
            [current setVertexBuffer:owner.PathVertexBuffer offset:0 atIndex:LoopUIBufferIndexPathVertices];
            [current setVertexBytes:&pathUniforms length:sizeof(pathUniforms) atIndex:LoopUIBufferIndexUniforms];
            bound = BoundPipeline::Path;
            return current;
        };

        auto BindTexture = [&](id<MTLRenderCommandEncoder> current, u32 slot, TextureHandle texture)
        {
            if (!texture || boundTextures[slot] == texture) return;
            [current setFragmentTexture:(__bridge id<MTLTexture>)texture atIndex:slot];
            boundTextures[slot] = texture;
        };

        auto DrawQuads = [&](id<MTLRenderCommandEncoder> current, u32 start, u32 count)
        {
            [current setVertexBuffer:owner.InstanceBuffer offset:start * sizeof(DrawInstance) atIndex:LoopUIBufferIndexInstances];
            [current drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:6
                                 indexType:MTLIndexTypeUInt16
                               indexBuffer:owner.QuadIndexBuffer
                         indexBufferOffset:0
                             instanceCount:count];
        };

        for (u32 commandIndex = 0; commandIndex < drawList.Commands.Count; ++commandIndex)
        {
            const DrawCommand& command = drawList.Commands.Data[commandIndex];
            switch (command.Kind)
            {
            case DrawCommandKind::Quads:
            {
                id<MTLRenderCommandEncoder> current = BindQuadPipeline();
                BindTexture(current, LoopUITextureIndexPrimary, command.Texture);
                BindTexture(current, LoopUITextureIndexGlyph, command.GlyphTexture);
                DrawQuads(current, command.Start, command.Count);
                break;
            }

            case DrawCommandKind::Paths:
                [BindPathPipeline() drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                               indexCount:command.Count
                                                indexType:MTLIndexTypeUInt32
                                              indexBuffer:owner.PathIndexBuffer
                                        indexBufferOffset:command.Start * sizeof(u32)];
                break;

            case DrawCommandKind::Material:
            {
                const MaterialPassData& pass = drawList.MaterialPasses.Data[command.Start];
                SubmitMaterialPass(pass);
                EnsureNoiseTexture();
                id<MTLRenderCommandEncoder> current = BindQuadPipeline();
                BindTexture(current, LoopUITextureIndexNoise, (__bridge TextureHandle)owner.NoiseTexture);
                DrawQuads(current, pass.InstanceIndex, 1);
                break;
            }
            }
        }
    }

    static_assert(Image::Internal::c_maxImageDimension <= 16384);

    u32 Backend::MaxImageTextureDimension()
    {
        id<MTLDevice> device = MetalOwner().Device;
        if ([device supportsFamily:MTLGPUFamilyApple7] || [device supportsFamily:MTLGPUFamilyMac2])
        {
            return Image::Internal::c_maxImageDimension;
        }
        return 8192;
    }

    Backend::ImageAllocation Backend::AllocateImageTexture(const Image::PixelView& pixels, bool mipmaps,
        Image::PlatformError* outError)
    {
        @autoreleasepool
        {
            MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                                 width:pixels.Width
                                                                                                height:pixels.Height
                                                                                             mipmapped:mipmaps];
            descriptor.storageMode = MTLStorageModeShared;
            descriptor.usage = MTLTextureUsageShaderRead | (mipmaps ? MTLTextureUsageRenderTarget : 0);
            id<MTLTexture> texture = [MetalOwner().Device newTextureWithDescriptor:descriptor];
            if (!texture)
            {
                if (outError) *outError = { S("metal"), -2 };
                return {};
            }
            texture.label = @"LoopUI image";
            return { MetalRetainObject(texture), false };
        }
    }

    bool Backend::UploadImageTexture(TextureHandle handle, const Image::PixelView& pixels, Image::PlatformError* outError)
    {
        @autoreleasepool
        {
            id<MTLTexture> texture = (__bridge id<MTLTexture>)handle;
            [texture replaceRegion:MTLRegionMake2D(0, 0, pixels.Width, pixels.Height)
                       mipmapLevel:0
                         withBytes:pixels.Data
                       bytesPerRow:pixels.Stride];

            if (texture.mipmapLevelCount > 1)
            {
                id<MTLCommandBuffer> commandBuffer = [MetalOwner().CommandQueue commandBuffer];
                if (!commandBuffer)
                {
                    if (outError) *outError = { S("metal"), -3 };
                    return false;
                }
                commandBuffer.label = @"LoopUI image mip upload";
                id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
                if (!blit)
                {
                    if (outError) *outError = { S("metal"), -4 };
                    return false;
                }
                [blit generateMipmapsForTexture:texture];
                [blit endEncoding];
                [commandBuffer commit];
            }
            return true;
        }
    }

    Image::PlatformError Backend::ImageTooLargeError() { return { S("metal"), -1 }; }
}
