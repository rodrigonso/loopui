#include "loopui/pch_platform.h"
#include "loopui/core/time.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/glyph_atlas.h"
#include "loopui/platform/renderer/metal/metal_renderer.h"
#include "loopui/platform/windowing/macos/macos_windowing_internal.h"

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

        id<MTLRenderPipelineState> CreateRenderPipeline(NSString* label, NSString* vertexName, NSString* fragmentName)
        {
            LoopUIMetalOwner* owner = MetalOwner();
            MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
            descriptor.label = label;
            descriptor.vertexFunction = LoadFunction(vertexName);
            descriptor.fragmentFunction = LoadFunction(fragmentName);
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

        Target* AllocateTarget(void* nativeWindow)
        {
            S_FAIL_IF(!g_rendererState, S("Render targets need a process initialized with graphics"));
            for (Target& target : g_rendererState->Targets)
            {
                if (target.InUse) continue;
                target = {};
                target.InUse = true;
                target.NativeWindow = nativeWindow;
                return &target;
            }
            S_FAIL(S("Metal renderer ran out of render targets"));
            return nullptr;
        }

        void ReleaseTarget(Target* target)
        {
            MetalReleaseObject(&target->LayerHandle);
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
            state->ShaderBackdropShrinkPending = pending;
        }
    }

    void MetalEnsureCorePipeline()
    {
        LoopUIMetalOwner* owner = MetalOwner();
        if (owner.QuadPipeline) return;

        owner.QuadPipeline = CreateRenderPipeline(@"LoopUI quads", @"loopui_quad_vertex", @"loopui_quad_fragment");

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

        constexpr u32 noiseDimension = 256;
        u8 noise[noiseDimension * noiseDimension];
        u32 randomState = 0x9E3779B9u;
        auto NextRandom = [&randomState]() -> f32
        {
            randomState ^= randomState << 13;
            randomState ^= randomState >> 17;
            randomState ^= randomState << 5;
            return (f32)(randomState & 0xFFFFFFu) / (f32)0xFFFFFFu;
        };
        for (u32 index = 0; index < noiseDimension * noiseDimension; ++index)
        {
            const f32 average = (NextRandom() + NextRandom() + NextRandom() + NextRandom()) * 0.25f;
            noise[index] = (u8)(average * 255.0f + 0.5f);
        }

        owner.NoiseTexture =
            CreateTexture(MTLPixelFormatR8Unorm, noiseDimension, noiseDimension, MTLTextureUsageShaderRead, MTLStorageModeShared);
        [owner.NoiseTexture replaceRegion:MTLRegionMake2D(0, 0, noiseDimension, noiseDimension)
                              mipmapLevel:0
                                withBytes:noise
                              bytesPerRow:noiseDimension];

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
            g_rendererState = SArena_PushAndZeroStruct(permanentArena, RendererState);
            Internal::InitializeFrameState(permanentArena);

            LoopUIMetalOwner* owner = [[LoopUIMetalOwner alloc] init];
            owner.Device = MTLCreateSystemDefaultDevice();
            if (!owner.Device) FailMetal("MTLCreateSystemDefaultDevice");

            owner.CommandQueue = [owner.Device newCommandQueue];
            if (!owner.CommandQueue) FailMetal("command queue creation");
            owner.CommandQueue.label = @"LoopUI render queue";

            NSURL* libraryURL = [[NSBundle mainBundle] URLForResource:@"LoopUI" withExtension:@"metallib"];
            if (!libraryURL)
            {
                Log::Error("Metal renderer: LoopUI.metallib is missing from NSBundle Resources");
                S_FAIL(S("LoopUI.metallib missing"));
            }

            NSError* libraryError = nil;
            owner.Library = [owner.Device newLibraryWithURL:libraryURL error:&libraryError];
            if (!owner.Library) FailMetal("offline LoopUI.metallib load", libraryError);
            owner.Library.label = @"LoopUI offline shaders";

            g_rendererState->OwnerHandle = MetalRetainObject(owner);
            MetalEnsureCorePipeline();
            InitializeTextResources(permanentArena);
            InitializeImageResources(permanentArena);
            InitializeShaderResources(permanentArena);
        }
    }

    void Shutdown()
    {
        @autoreleasepool
        {
            if (!g_rendererState) return;

            if (g_rendererState->FrameActive) CancelFrame();

            LoopUIMetalOwner* owner = MetalOwner();
            for (u32 index = 0; index < c_maxFramesInFlight; ++index) dispatch_semaphore_wait(owner.FrameSemaphore, DISPATCH_TIME_FOREVER);
            for (u32 index = 0; index < c_maxFramesInFlight; ++index) dispatch_semaphore_signal(owner.FrameSemaphore);

            ReleaseRetainedTextures();
            ReleaseTextResources();
            ReleaseImageResources();
            ReleaseShaderResources();
            MaterialReleaseResources();
            CustomShaderReleaseResources();
            for (Target& target : g_rendererState->Targets) ReleaseTarget(&target);

            owner.RenderEncoder = nil;
            owner.CommandBuffer = nil;
            owner.Drawable = nil;
            owner.Target = nil;
            owner.Layer = nil;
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
        @autoreleasepool
        {
            S_FAIL_IF(!window.IsValid(), S("A window target needs a window"));
            CAMetalLayer* layer = (__bridge CAMetalLayer*)Windowing::Internal::GetMetalLayer(window);
            S_FAIL_IF(!layer, S("The windowing backend did not publish a CAMetalLayer"));
            Target* target = AllocateTarget(window.Value);
            LoopUIMetalOwner* owner = MetalOwner();
            layer.device = owner.Device;
            layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
            layer.framebufferOnly = NO;
            layer.maximumDrawableCount = c_maxFramesInFlight;
            layer.presentsWithTransaction = NO;
            target->LayerHandle = MetalRetainObject(layer);
            return target;
        }
    }

    Target* CreateTextureTarget() { return AllocateTarget(nullptr); }

    void DestroyTarget(Target* target)
    {
        if (!target) return;
        @autoreleasepool
        {
            S_FAIL_IF(g_rendererState->CurrentTarget == target, S("A render target cannot be destroyed while it records a frame"));
            ReleaseTarget(target);
        }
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

            Internal::BeginRecording(size);
            if (size.Width == 0 || size.Height == 0)
            {
                return;
            }

            const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
            LoopUIMetalOwner* owner = MetalOwner();
            u64 waitStart = Time::GetHighResTicks();
            dispatch_semaphore_wait(owner.FrameSemaphore, DISPATCH_TIME_FOREVER);
            g_rendererState->WaitMs = (f32)((f64)(Time::GetHighResTicks() - waitStart) * ticksToMs);

            if (target->NativeWindow)
            {
                CAMetalLayer* layer = (__bridge CAMetalLayer*)target->LayerHandle;
                owner.Layer = layer;
                if (target->Width != size.Width || target->Height != size.Height)
                {
                    layer.drawableSize = CGSizeMake(size.Width, size.Height);
                    target->Width = size.Width;
                    target->Height = size.Height;
                }

                waitStart = Time::GetHighResTicks();
                owner.Drawable = [layer nextDrawable];
                g_rendererState->WaitMs += (f32)((f64)(Time::GetHighResTicks() - waitStart) * ticksToMs);
                if (!owner.Drawable)
                {
                    dispatch_semaphore_signal(owner.FrameSemaphore);
                    owner.Layer = nil;
                    return;
                }
                owner.Target = owner.Drawable.texture;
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
                owner.Drawable = nil;
                owner.Target = nil;
                owner.Layer = nil;
                dispatch_semaphore_signal(owner.FrameSemaphore);
                return;
            }
            owner.CommandBuffer.label = @"LoopUI frame";

            ApplyShrinkSignals();
            PrepareTextFrame();
            CollectReleasedImageResources();

            g_rendererState->FrameResourceIndex = (u32)(g_rendererState->SubmittedFrameCount % c_maxFramesInFlight);
            g_rendererState->CurrentTarget = target;
            g_rendererState->FrameActive = true;
        }
    }

    void EndFrame()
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

            const Size32 size = g_frameState->CurrentFrameSize;
            CountFrameDraws();
            SubmitFramePasses(size.Width, size.Height);
            if (!g_rendererState->RenderPassStarted) MetalEnsureRenderEncoder(false);
            MetalEndRenderEncoder();

            id<MTLCommandBuffer> commandBuffer = owner.CommandBuffer;
            id<CAMetalDrawable> drawable = owner.Drawable;
            Target* target = g_rendererState->CurrentTarget;
            dispatch_semaphore_t semaphore = owner.FrameSemaphore;
            __weak LoopUIMetalOwner* weakOwner = owner;
            [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
                LoopUIMetalOwner* strongOwner = weakOwner;
                const CFTimeInterval start = completed.GPUStartTime;
                const CFTimeInterval end = completed.GPUEndTime;
                if (strongOwner && end > start && start > 0.0)
                {
                    strongOwner->GpuTimeMs.store((float)((end - start) * 1000.0), std::memory_order_relaxed);
                }
                dispatch_semaphore_signal(semaphore);
            }];
            if (drawable) [commandBuffer presentDrawable:drawable];
            [commandBuffer commit];
            g_rendererState->SubmittedFrameCount++;
            target->HasCompletedFrame = !target->NativeWindow;

            ReleaseRetainedTextures();
            ReleaseDeferredShaders();
            owner.RenderEncoder = nil;
            owner.CommandBuffer = nil;
            owner.Drawable = nil;
            owner.Target = nil;
            owner.Layer = nil;

            SArena_Reset(g_frameState->PathScratchArena);
            g_rendererState->CurrentTarget = nullptr;
            g_rendererState->FrameActive = false;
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
            ReleaseRetainedTextures();
            ReleaseDeferredShaders();
            owner.RenderEncoder = nil;
            owner.CommandBuffer = nil;
            owner.Drawable = nil;
            owner.Target = nil;
            owner.Layer = nil;

            dispatch_semaphore_signal(owner.FrameSemaphore);
            SArena_Reset(g_frameState->PathScratchArena);
            g_rendererState->CurrentTarget = nullptr;
            g_rendererState->FrameActive = false;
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

    FramePixels ReadTarget(Target* target, Rect32 region, SArena* arena)
    {
        @autoreleasepool
        {
            FramePixels result = {};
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

            result = { width, height, stride, (byte*)SArena_Alloc(arena, (size_t)stride * height, 4) };
            memcpy(result.Pixels, readback.contents, (size_t)stride * height);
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
            MetalEnsurePathPipeline();
            EnsurePathBufferCapacity(drawList.PathVertices.Count, drawList.PathIndices.Count);
            memcpy(owner.PathVertexBuffer.contents, drawList.PathVertices.Data,
                drawList.PathVertices.Count * sizeof(PathInternal::MeshVertex));
            memcpy(owner.PathIndexBuffer.contents, drawList.PathIndices.Data, drawList.PathIndices.Count * sizeof(u32));
        }

        LoopUIQuadUniforms quadUniforms = {};
        quadUniforms.ViewportW = (f32)viewportWidth;
        quadUniforms.ViewportH = (f32)viewportHeight;
        LoopUIPathUniforms pathUniforms = { (f32)viewportWidth, (f32)viewportHeight, 0.0f, 0.0f };

        enum class BoundPipeline : u8
        {
            None,
            Quad,
            Path,
            CustomShader,
        };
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
            [encoder setFragmentSamplerState:owner.PointClampSampler atIndex:LoopUISamplerIndexPointClamp];
            [encoder setFragmentSamplerState:owner.LinearClampSampler atIndex:LoopUISamplerIndexLinearClamp];
            [encoder setFragmentSamplerState:owner.PointRepeatSampler atIndex:LoopUISamplerIndexPointRepeat];
            [encoder setFragmentSamplerState:owner.LinearClampSampler atIndex:LoopUISamplerIndexImageLinear];
            id<MTLTexture> initialTextures[4] = {
                owner.WhiteTexture,
                owner.MaterialOutputTexture ? owner.MaterialOutputTexture : owner.WhiteTexture,
                owner.NoiseTexture,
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
                DrawQuads(BindQuadPipeline(), pass.InstanceIndex, 1);
                break;
            }

            case DrawCommandKind::CustomShader:
            {
                const CustomShaderPassData& pass = drawList.CustomShaderPasses.Data[command.Start];
                id<MTLRenderPipelineState> customPipeline = (__bridge id<MTLRenderPipelineState>)pass.Shader;
                if (!customPipeline) break;

                id<MTLTexture> backdrop = MetalPrepareCustomShaderBackdrop(pass);
                id<MTLTexture> fallback = MetalCustomShaderTransparentTexture();
                id<MTLRenderCommandEncoder> current = Encoder();

                [current setRenderPipelineState:customPipeline];
                [current setVertexBuffer:owner.QuadVertexBuffer offset:0 atIndex:LoopUIBufferIndexQuadVertices];
                [current setVertexBytes:&quadUniforms length:sizeof(quadUniforms) atIndex:LoopUIBufferIndexUniforms];
                [current setFragmentBytes:&pass.Uniforms length:sizeof(pass.Uniforms) atIndex:LoopUIBufferIndexUniforms];
                [current setFragmentTexture:backdrop atIndex:0];
                for (u32 slot = 0; slot < LoopUIShaderMaxTextures; ++slot)
                {
                    id<MTLTexture> tex = pass.Textures[slot] ? (__bridge id<MTLTexture>)pass.Textures[slot] : fallback;
                    [current setFragmentTexture:tex atIndex:slot + 1];
                }
                DrawQuads(current, pass.InstanceIndex, 1);

                id<MTLTexture> restoreTextures[4] = {
                    owner.WhiteTexture,
                    owner.MaterialOutputTexture ? owner.MaterialOutputTexture : owner.WhiteTexture,
                    owner.NoiseTexture,
                    owner.WhiteTexture,
                };
                for (u32 slot = 0; slot < 4; ++slot)
                {
                    [current setFragmentTexture:restoreTextures[slot] atIndex:slot];
                    boundTextures[slot] = (__bridge void*)restoreTextures[slot];
                }
                [current setFragmentTexture:fallback atIndex:4];
                bound = BoundPipeline::CustomShader;
                break;
            }
            }
        }
    }
}
