#include "loopui/pch_platform.h"
#include "loopui/core/time.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/internal/material.h"
#include "loopui/platform/renderer/internal/shader.h"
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

        id<MTLLibrary> LoadShaderLibrary(id<MTLDevice> device, const u8* bytes, size_t size, NSString* label)
        {
            NSError* error = nil;
            dispatch_data_t data = dispatch_data_create(bytes, size, nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
            id<MTLLibrary> library = [device newLibraryWithData:data error:&error];
            if (!library) FailMetal(label.UTF8String, error);
            library.label = label;
            return library;
        }

        id<MTLFunction> LoadFunction(id<MTLLibrary> library, NSString* name)
        {
            id<MTLFunction> function = [library newFunctionWithName:name];
            if (!function)
            {
                Log::Error("Metal renderer: function '%s' is missing from '%s'", name.UTF8String, library.label.UTF8String);
                S_FAIL(S("Metal shader function missing"));
            }
            return function;
        }

        MTLVertexDescriptor* VertexLayout(DrawCommandKind kind)
        {
            MTLVertexDescriptor* layout = [MTLVertexDescriptor vertexDescriptor];
            auto SetAttributes = [&](const auto& attributes)
            {
                u32 index = 0;
                for (const auto& attribute : attributes)
                {
                    MTLVertexAttributeDescriptor* field = layout.attributes[index++];
                    field.offset = attribute.Offset;
                    field.bufferIndex = attribute.Buffer;
                    switch (attribute.Format)
                    {
                    case LoopUIVertexFormat::Float: field.format = MTLVertexFormatFloat; break;
                    case LoopUIVertexFormat::Float2: field.format = MTLVertexFormatFloat2; break;
                    case LoopUIVertexFormat::Float4: field.format = MTLVertexFormatFloat4; break;
                    case LoopUIVertexFormat::UInt: field.format = MTLVertexFormatUInt; break;
                    }
                }
            };
            if (kind == DrawCommandKind::Paths)
            {
                layout.layouts[LoopUIBufferIndexPathVertices].stride = sizeof(LoopUIPathVertex);
                SetAttributes(LoopUIPathAttributes);
            }
            else
            {
                layout.layouts[LoopUIBufferIndexQuadVertices].stride = sizeof(LoopUIQuadVertex);
                layout.layouts[LoopUIBufferIndexInstances].stride = sizeof(LoopUIDrawInstance);
                layout.layouts[LoopUIBufferIndexInstances].stepFunction = MTLVertexStepFunctionPerInstance;
                SetAttributes(LoopUIQuadAttributes);
            }
            return layout;
        }

        MTLPixelFormat ShaderPixelFormat(GPU::ShaderFormat format)
        {
            return format == GPU::ShaderFormat::RGBA16Float ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;
        }

        id<MTLRenderPipelineState> CreateRenderPipeline(DrawCommandKind kind, NSString* label, NSString* fragment,
            id<MTLLibrary> library = nil, GPU::ShaderFormat format = GPU::ShaderFormat::BGRA8)
        {
            LoopUIMetalOwner* owner = MetalOwner();
            MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
            descriptor.label = label;
            descriptor.vertexFunction = LoadFunction(owner.Library, kind == DrawCommandKind::Paths ? @"loopui_path_vertex" : @"loopui_quad_vertex");
            descriptor.fragmentFunction = LoadFunction(library ? library : owner.Library, fragment);
            descriptor.vertexDescriptor = VertexLayout(kind);
            descriptor.rasterSampleCount = 1;
            MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
            color.pixelFormat = ShaderPixelFormat(format);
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

        id<MTLRenderPipelineState> QuadPipeline(LoopUIMetalOwner* owner, GPU::ShaderFormat format = GPU::ShaderFormat::BGRA8)
        {
            auto& pipeline = owner->QuadPipelines[(u8)format];
            if (!pipeline) pipeline = CreateRenderPipeline(DrawCommandKind::Quads, @"LoopUI quads", @"loopui_quad_fragment", nil, format);
            return pipeline;
        }

        id<MTLSamplerState> CreateSampler(MTLSamplerAddressMode addressMode, bool linear)
        {
            MTLSamplerDescriptor* descriptor = [[MTLSamplerDescriptor alloc] init];
            descriptor.minFilter = descriptor.magFilter = linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
            descriptor.mipFilter = linear ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNotMipmapped;
            descriptor.sAddressMode = addressMode;
            descriptor.tAddressMode = addressMode;
            descriptor.rAddressMode = addressMode;
            descriptor.normalizedCoordinates = YES;
            id<MTLSamplerState> sampler = [MetalOwner().Device newSamplerStateWithDescriptor:descriptor];
            if (!sampler) FailMetal("sampler creation");
            return sampler;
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

        template <typename T>
        void UploadDrawBuffer(const SArray<T>& data, u32 minimum, bool shrink, id<MTLBuffer> __strong& buffer, NSString* label)
        {
            const u32 capacity = (u32)(buffer.length / sizeof(T));
            const u32 next = DrawBufferCapacity(capacity, data.Count, minimum, shrink);
            if (next != capacity)
            {
                buffer = [MetalOwner().Device newBufferWithLength:next * sizeof(T) options:MTLResourceStorageModeShared];
                if (!buffer) FailMetal(label.UTF8String);
                buffer.label = label;
            }
            if (data.Count) memcpy(buffer.contents, data.Data, data.Count * sizeof(T));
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

            const bool pending = g_frameState->ShrinkTriggered;
            for (auto& buffers : MetalOwner()->DrawBuffers)
            {
                buffers.ShrinkQuads = pending;
                buffers.ShrinkPaths = pending;
            }
            g_rendererState->MaterialDownShrinkPending = pending;
        }

        void FinishFrame(LoopUIMetalOwner* owner)
        {
            Internal::EndRecording();
            owner.RenderEncoder = nil;
            owner.CommandBuffer = nil;
            owner.Target = nil;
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

    static void InitializeCorePipeline(LoopUIMetalOwner* owner)
    {
        QuadPipeline(owner);
        owner.FlatAlphaPipeline = CreateRenderPipeline(DrawCommandKind::Quads, @"LoopUI flat alpha", @"loopui_quad_flat");
        owner.RingPipeline = CreateRenderPipeline(DrawCommandKind::Quads, @"LoopUI rings", @"loopui_quad_ring");

        owner.QuadVertexBuffer = [owner.Device newBufferWithBytes:LoopUIQuadVertices
                                                           length:sizeof(LoopUIQuadVertices)
                                                          options:MTLResourceStorageModeShared];
        owner.QuadIndexBuffer = [owner.Device newBufferWithBytes:LoopUIQuadIndices
                                                          length:sizeof(LoopUIQuadIndices)
                                                         options:MTLResourceStorageModeShared];
        if (!owner.QuadVertexBuffer || !owner.QuadIndexBuffer)
        {
            FailMetal("static quad buffer allocation");
        }

        owner->Samplers[LoopUISamplerIndexPointClamp] = CreateSampler(MTLSamplerAddressModeClampToEdge, false);
        owner->Samplers[LoopUISamplerIndexLinearClamp] = CreateSampler(MTLSamplerAddressModeClampToEdge, true);
        owner->Samplers[LoopUISamplerIndexPointRepeat] = CreateSampler(MTLSamplerAddressModeRepeat, false);
        owner->Samplers[LoopUISamplerIndexLinearRepeat] = CreateSampler(MTLSamplerAddressModeRepeat, true);
        owner->Samplers[LoopUISamplerIndexPointMirror] = CreateSampler(MTLSamplerAddressModeMirrorRepeat, false);
        owner->Samplers[LoopUISamplerIndexLinearMirror] = CreateSampler(MTLSamplerAddressModeMirrorRepeat, true);

        owner.WhiteTexture = CreateTexture(MTLPixelFormatBGRA8Unorm, 1, 1, MTLTextureUsageShaderRead, MTLStorageModeShared);
        const u32 white = 0xFFFFFFFFu;
        [owner.WhiteTexture replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&white bytesPerRow:sizeof(white)];
    }

    id<MTLRenderCommandEncoder> MetalEnsureRenderEncoder(id<MTLTexture> intermediate)
    {
        LoopUIMetalOwner* owner = MetalOwner();
        if (owner.RenderEncoder) return owner.RenderEncoder;
        if (!owner.CommandBuffer || !owner.Target) return nil;

        MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.colorAttachments[0].texture = intermediate ? intermediate : owner.Target;
        const bool loadColor = !intermediate && g_rendererState->RenderPassStarted;
        descriptor.colorAttachments[0].loadAction = loadColor ? MTLLoadActionLoad : MTLLoadActionClear;
        descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;

        if (intermediate) descriptor.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        else if (!loadColor)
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
            intermediate ? (f64)intermediate.width : (f64)g_frameState->CurrentFrameSize.Width,
            intermediate ? (f64)intermediate.height : (f64)g_frameState->CurrentFrameSize.Height,
            0.0,
            1.0,
        };
        [owner.RenderEncoder setViewport:viewport];
        [owner.RenderEncoder setCullMode:MTLCullModeNone];
        [owner.RenderEncoder setFrontFacingWinding:MTLWindingCounterClockwise];
        if (!intermediate) g_rendererState->RenderPassStarted = true;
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

            owner.Library = LoadShaderLibrary(owner.Device, g_loopui_metallib, sizeof(g_loopui_metallib), @"LoopUI offline shaders");

            g_rendererState->OwnerHandle = MetalRetainObject(owner);
            InitializeCorePipeline(owner);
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
            ClearShaderResources();
            MaterialReleaseResources();
            for (Target& target : g_rendererState->Targets) ReleaseTarget(&target);

            owner.RenderEncoder = nil;
            owner.CommandBuffer = nil;
            owner.Target = nil;
            owner.PathPipeline = nil;
            for (auto& pipeline : owner->QuadPipelines) pipeline = nil;
            owner.FlatAlphaPipeline = nil;
            owner.RingPipeline = nil;
            owner.QuadVertexBuffer = nil;
            owner.QuadIndexBuffer = nil;
            owner.WhiteTexture = nil;
            owner.NoiseTexture = nil;
            for (auto& sampler : owner->Samplers) sampler = nil;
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
            TrimShaderResources();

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
                Internal::EndRecording();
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
            if (!g_rendererState->RenderPassStarted) MetalEnsureRenderEncoder();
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
                Internal::EndRecording();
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
        auto& buffers = owner->DrawBuffers[g_rendererState->FrameResourceIndex];
        UploadDrawBuffer(drawList.Instances, c_initialDrawInstanceCapacity, buffers.ShrinkQuads, buffers.Instances, @"LoopUI quad instances");
        UploadDrawBuffer(drawList.Clips, c_initialClipCapacity, buffers.ShrinkQuads, buffers.Clips, @"LoopUI clips");
        buffers.ShrinkQuads = false;

        if (drawList.PathIndices.Count > 0)
        {
            if (!owner.PathPipeline)
            {
                owner.PathPipeline = CreateRenderPipeline(DrawCommandKind::Paths, @"LoopUI paths", @"loopui_path_fragment");
            }
            UploadDrawBuffer(drawList.PathVertices, c_initialPathVertexCapacity, buffers.ShrinkPaths, buffers.PathVertices,
                @"LoopUI path vertices");
            UploadDrawBuffer(drawList.PathIndices, c_initialPathIndexCapacity, buffers.ShrinkPaths, buffers.PathIndices,
                @"LoopUI path indices");
            buffers.ShrinkPaths = false;
        }

        const LoopUIViewport viewport = { (f32)viewportWidth, (f32)viewportHeight, 0.0f, 0.0f };

        id<MTLRenderCommandEncoder> encoder = nil;
        id<MTLRenderPipelineState> bound = nil;
        void* boundTextures[4] = {};

        auto Encoder = [&]() -> id<MTLRenderCommandEncoder>
        {
            id<MTLRenderCommandEncoder> current = MetalEnsureRenderEncoder();
            if (current == encoder) return current;

            encoder = current;
            bound = nil;
            [encoder setVertexBytes:&viewport length:sizeof(viewport) atIndex:LoopUIBufferIndexUniforms];
            [encoder setVertexBuffer:buffers.Clips offset:0 atIndex:LoopUIBufferIndexClips];
            [encoder setFragmentBuffer:buffers.Clips offset:0 atIndex:LoopUIBufferIndexClips];
            for (u32 slot = 0; slot < LoopUISamplerCount; ++slot)
                [encoder setFragmentSamplerState:owner->Samplers[slot] atIndex:slot];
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

        auto BindPipeline = [&](id<MTLRenderPipelineState> pipeline) -> id<MTLRenderCommandEncoder>
        {
            id<MTLRenderCommandEncoder> current = Encoder();
            if (bound == pipeline) return current;
            [current setRenderPipelineState:pipeline];
            if (pipeline == owner.PathPipeline)
                [current setVertexBuffer:buffers.PathVertices offset:0 atIndex:LoopUIBufferIndexPathVertices];
            else if (!bound || bound == owner.PathPipeline)
                [current setVertexBuffer:owner.QuadVertexBuffer offset:0 atIndex:LoopUIBufferIndexQuadVertices];
            bound = pipeline;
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
            [current setVertexBuffer:buffers.Instances offset:start * sizeof(DrawInstance) atIndex:LoopUIBufferIndexInstances];
            [current drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:sizeof(LoopUIQuadIndices) / sizeof(LoopUIQuadIndices[0])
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
                id<MTLRenderPipelineState> pipeline = nil;
                switch (command.Mode)
                {
                case QuadMode::Standard:
                case QuadMode::Opaque: pipeline = QuadPipeline(owner); break;
                case QuadMode::FlatAlpha: pipeline = owner.FlatAlphaPipeline; break;
                case QuadMode::Ring: pipeline = owner.RingPipeline; break;
                }
                id<MTLRenderCommandEncoder> current = BindPipeline(pipeline);
                BindTexture(current, LoopUITextureIndexPrimary, command.Texture);
                BindTexture(current, LoopUITextureIndexGlyph, command.GlyphTexture);
                DrawQuads(current, command.Start, command.Count);
                break;
            }

            case DrawCommandKind::Paths:
                [BindPipeline(owner.PathPipeline) drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                                              indexCount:command.Count
                                                               indexType:MTLIndexTypeUInt32
                                                             indexBuffer:buffers.PathIndices
                                                       indexBufferOffset:command.Start * sizeof(u32)];
                break;

            case DrawCommandKind::Shader:
            {
                const auto& pass = *command.Pass;
                CountShaderPass(pass, drawList.Instances.Data[command.Start]);
                if (pass.Output)
                {
                    if (pass.Backdrop && !g_rendererState->RenderPassStarted) MetalEnsureRenderEncoder();
                    MetalEndRenderEncoder();
                    MetalEnsureRenderEncoder(MetalObject(pass.Output->Texture));
                }
                const auto format = pass.Output ? pass.Output->Format : GPU::ShaderFormat::BGRA8;
                id<MTLRenderPipelineState> pipeline = pass.Program ? MetalObject(GetShaderPipeline(*pass.Program, format))
                                                                  : QuadPipeline(owner, format);
                id<MTLRenderCommandEncoder> current = BindPipeline(pipeline);
                if (pass.Program)
                {
                    [current setFragmentBytes:pass.Uniforms length:pass.UniformBytes atIndex:LoopUIBufferIndexShader];
                    for (u32 i = 0; i < pass.InputCount; ++i)
                        [current setFragmentTexture:MetalObject(pass.Inputs[i]) atIndex:LoopUITextureIndexShader + i];
                }
                else
                {
                    BindTexture(current, LoopUITextureIndexPrimary, pass.Backdrop ? (__bridge TextureHandle)owner.Target : pass.Inputs[0]);
                }
                DrawQuads(current, command.Start, 1);
                if (pass.Output) MetalEndRenderEncoder();
                break;
            }

            case DrawCommandKind::Material:
            {
                const MaterialPassData& pass = drawList.MaterialPasses.Data[command.Start];
                SubmitMaterialPass(pass);
                EnsureNoiseTexture();
                id<MTLRenderCommandEncoder> current = BindPipeline(QuadPipeline(owner));
                BindTexture(current, LoopUITextureIndexNoise, (__bridge TextureHandle)owner.NoiseTexture);
                DrawQuads(current, pass.InstanceIndex, 1);
                break;
            }
            }
        }
    }

    void* Backend::CreateShaderPipeline(const GPU::Internal::Program& program, GPU::ShaderFormat format)
    {
        id<MTLLibrary> library = LoadShaderLibrary(MetalOwner().Device, program.Data, program.Size, @"LoopUI app shader");
        return MetalRetainObject(CreateRenderPipeline(DrawCommandKind::Quads, library.label, @"loopui_app_fragment", library, format));
    }

    void Backend::ReleaseShaderPipeline(void* pipeline) { MetalReleaseObject(&pipeline); }

    void Backend::CreateShaderSurface(ShaderSurface& surface)
    {
        surface.Texture = MetalRetainObject(CreateTexture(ShaderPixelFormat(surface.Format), surface.Size.Width, surface.Size.Height,
            MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget, MTLStorageModePrivate));
    }

    void Backend::ReleaseShaderSurface(ShaderSurface& surface)
    {
        MetalReleaseObject(&surface.Texture);
        surface = {};
    }

    Size32 Backend::BackdropSize()
    {
        id<MTLTexture> texture = MetalOwner().Target;
        return { (u32)texture.width, (u32)texture.height };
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
