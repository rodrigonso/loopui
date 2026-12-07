#include "loopui/pch_platform.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/metal/metal_renderer_internal.h"
#include "loopui/platform/renderer/internal/material.h"

namespace Renderer
{
    bool Backend::CanCaptureBackdrop() { return g_rendererState && g_rendererState->FrameActive && MetalOwner().Target != nil; }

    namespace
    {
        id<MTLComputePipelineState> CreateComputePipeline(NSString* name)
        {
            LoopUIMetalOwner* owner = MetalOwner();
            id<MTLFunction> function = [owner.Library newFunctionWithName:name];
            if (!function)
            {
                Log::Error("Metal renderer: compute function '%s' is missing from LoopUI.metallib", name.UTF8String);
                S_FAIL(S("Metal compute shader missing"));
            }

            NSError* error = nil;
            id<MTLComputePipelineState> pipeline = [owner.Device newComputePipelineStateWithFunction:function error:&error];
            if (!pipeline)
            {
                const char* detail = error.localizedDescription.UTF8String;
                Log::Error("Metal renderer: compute pipeline '%s' failed: %s", name.UTF8String, detail ? detail : "unknown Metal error");
                S_FAIL(S("Metal compute pipeline creation failed"));
            }
            return pipeline;
        }

        id<MTLTexture> CreateMaterialTexture(u32 width, u32 height, MTLPixelFormat format, NSString* label)
        {
            MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                                  width:width
                                                                                                 height:height
                                                                                              mipmapped:NO];
            descriptor.storageMode = MTLStorageModePrivate;
            descriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
            id<MTLTexture> texture = [MetalOwner().Device newTextureWithDescriptor:descriptor];
            if (!texture)
            {
                Log::Error("Metal renderer: could not allocate %ux%u material texture", width, height);
                S_FAIL(S("Metal material texture allocation failed"));
            }
            texture.label = label;
            return texture;
        }

        void EnsureMaterialResources(u32 requiredWidth, u32 requiredHeight)
        {
            LoopUIMetalOwner* owner = MetalOwner();
            MaterialResources& resources = g_rendererState->Material;

            if (!owner.DownscalePipeline) owner.DownscalePipeline = CreateComputePipeline(@"loopui_downscale");
            if (!owner.KawasePipeline) owner.KawasePipeline = CreateComputePipeline(@"loopui_kawase_blur");
            if (!owner.ComposePipeline) owner.ComposePipeline = CreateComputePipeline(@"loopui_compose");

            ResizeAction fullAction = ShouldResize2D(resources.FullWidth, resources.FullHeight, requiredWidth, requiredHeight,
                owner.MaterialFullTexture != nil, g_rendererState->MaterialFullShrinkPending);
            g_rendererState->MaterialFullShrinkPending = false;
            if (fullAction != ResizeAction::None)
            {
                const u32 allocationWidth = fullAction == ResizeAction::Shrink ? requiredWidth : max(requiredWidth, resources.FullWidth);
                const u32 allocationHeight =
                    fullAction == ResizeAction::Shrink ? requiredHeight : max(requiredHeight, resources.FullHeight);
                // The copy of the drawable keeps its format, so the blit can fill it.
                owner.MaterialFullTexture =
                    CreateMaterialTexture(allocationWidth, allocationHeight, MTLPixelFormatBGRA8Unorm, @"LoopUI material source");
                resources.FullWidth = allocationWidth;
                resources.FullHeight = allocationHeight;
            }

            const u32 downWidth = (requiredWidth + 3) / 4;
            const u32 downHeight = (requiredHeight + 3) / 4;
            ResizeAction downAction = ShouldResize2D(resources.DownWidth, resources.DownHeight, downWidth, downHeight,
                owner.MaterialDownTexture != nil && owner.MaterialOutputTexture != nil, g_rendererState->MaterialDownShrinkPending);
            g_rendererState->MaterialDownShrinkPending = false;
            if (downAction != ResizeAction::None)
            {
                const u32 allocationWidth = downAction == ResizeAction::Shrink ? downWidth : max(downWidth, resources.DownWidth);
                const u32 allocationHeight = downAction == ResizeAction::Shrink ? downHeight : max(downHeight, resources.DownHeight);
                // Half floats, as on D3D11: 8-bit passes band a dark backdrop.
                owner.MaterialDownTexture =
                    CreateMaterialTexture(allocationWidth, allocationHeight, MTLPixelFormatRGBA16Float, @"LoopUI material blur ping");
                owner.MaterialOutputTexture =
                    CreateMaterialTexture(allocationWidth, allocationHeight, MTLPixelFormatRGBA16Float, @"LoopUI material blur output");
                resources.DownWidth = allocationWidth;
                resources.DownHeight = allocationHeight;
            }
        }

        MTLSize ThreadgroupSize(id<MTLComputePipelineState> pipeline)
        {
            const NSUInteger width = min((u32)pipeline.threadExecutionWidth, 16u);
            const NSUInteger maximumHeight = max(1u, (u32)pipeline.maxTotalThreadsPerThreadgroup / (u32)width);
            return MTLSizeMake(width, min((u32)maximumHeight, 16u), 1);
        }

        void Dispatch(id<MTLComputeCommandEncoder> encoder, id<MTLComputePipelineState> pipeline, u32 width, u32 height)
        {
            [encoder dispatchThreads:MTLSizeMake(width, height, 1) threadsPerThreadgroup:ThreadgroupSize(pipeline)];
        }
    }

    void MaterialReleaseResources()
    {
        if (!g_rendererState) return;
        LoopUIMetalOwner* owner = MetalOwner();
        owner.DownscalePipeline = nil;
        owner.KawasePipeline = nil;
        owner.ComposePipeline = nil;
        owner.MaterialFullTexture = nil;
        owner.MaterialDownTexture = nil;
        owner.MaterialOutputTexture = nil;
        g_rendererState->Material = {};
    }

    void SubmitMaterialPass(const MaterialPassData& pass)
    {
        LoopUIMetalOwner* owner = MetalOwner();
        if (!owner.CommandBuffer || !owner.Target) return;

        EnsureMaterialResources(pass.SrcW, pass.SrcH);
        if (!g_rendererState->RenderPassStarted)
        {
            MetalEnsureRenderEncoder(false);
        }
        MetalEndRenderEncoder();

        id<MTLBlitCommandEncoder> blit = [owner.CommandBuffer blitCommandEncoder];
        blit.label = @"LoopUI material backdrop copy";
        [blit copyFromTexture:owner.Target
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(pass.SrcX, pass.SrcY, 0)
                   sourceSize:MTLSizeMake(pass.SrcW, pass.SrcH, 1)
                    toTexture:owner.MaterialFullTexture
             destinationSlice:0
             destinationLevel:0
            destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];

        const BlurPlan plan = ComputeBlurPlan(pass.SrcW, pass.SrcH, pass.BlurSigma);
        const u32 downWidth = plan.DownWidth;
        const u32 downHeight = plan.DownHeight;

        id<MTLComputeCommandEncoder> compute = [owner.CommandBuffer computeCommandEncoder];
        compute.label = @"LoopUI material downscale blur compose";

        LoopUIDownscaleParams downscale = ComputeDownscaleParams(pass, plan);
        [compute setComputePipelineState:owner.DownscalePipeline];
        [compute setTexture:owner.MaterialFullTexture atIndex:LoopUITextureIndexComputeInput];
        [compute setTexture:owner.MaterialDownTexture atIndex:LoopUITextureIndexComputeOutput];
        [compute setBytes:&downscale length:sizeof(downscale) atIndex:LoopUIBufferIndexComputeParams];
        Dispatch(compute, owner.DownscalePipeline, downWidth, downHeight);

        [compute setComputePipelineState:owner.KawasePipeline];
        [compute setSamplerState:owner.LinearClampSampler atIndex:LoopUISamplerIndexComputeLinear];
        for (u32 index = 0; index < plan.Iterations; ++index)
        {
            const bool even = (index & 1) == 0;
            id<MTLTexture> input = even ? owner.MaterialDownTexture : owner.MaterialOutputTexture;
            id<MTLTexture> output = even ? owner.MaterialOutputTexture : owner.MaterialDownTexture;
            LoopUIKawaseParams params =
                ComputeKawaseParams(plan, g_rendererState->Material.DownWidth, g_rendererState->Material.DownHeight, index);

            [compute setTexture:input atIndex:LoopUITextureIndexComputeInput];
            [compute setTexture:output atIndex:LoopUITextureIndexComputeOutput];
            [compute setBytes:&params length:sizeof(params) atIndex:LoopUIBufferIndexComputeParams];
            Dispatch(compute, owner.KawasePipeline, downWidth, downHeight);
        }

        LoopUIComposeParams compose = ComputeComposeConstants(pass, plan);

        [compute setComputePipelineState:owner.ComposePipeline];
        [compute setTexture:owner.MaterialDownTexture atIndex:LoopUITextureIndexComputeInput];
        [compute setTexture:owner.MaterialOutputTexture atIndex:LoopUITextureIndexComputeOutput];
        [compute setBytes:&compose length:sizeof(compose) atIndex:LoopUIBufferIndexComputeParams];
        Dispatch(compute, owner.ComposePipeline, downWidth, downHeight);
        [compute endEncoding];
    }
}
