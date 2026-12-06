#include "loopui/pch_platform.h"
#include "loopui/platform/renderer/path_internal.h"
#include "loopui/platform/renderer/metal/metal_renderer_internal.h"

namespace Renderer
{
    void MetalEnsurePathPipeline()
    {
        LoopUIMetalOwner* owner = MetalOwner();
        if (owner.PathPipeline) return;

        id<MTLFunction> vertex = [owner.Library newFunctionWithName:@"loopui_path_vertex"];
        id<MTLFunction> fragment = [owner.Library newFunctionWithName:@"loopui_path_fragment"];
        if (!vertex || !fragment)
        {
            Log::Error("Metal renderer: path shader functions are missing from LoopUI.metallib");
            S_FAIL(S("Metal path shaders missing"));
        }

        MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
        descriptor.label = @"LoopUI paths";
        descriptor.vertexFunction = vertex;
        descriptor.fragmentFunction = fragment;
        descriptor.rasterSampleCount = 1;
        descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;

        MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
        color.blendingEnabled = YES;
        color.rgbBlendOperation = MTLBlendOperationAdd;
        color.alphaBlendOperation = MTLBlendOperationAdd;
        color.sourceRGBBlendFactor = MTLBlendFactorOne;
        color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        color.sourceAlphaBlendFactor = MTLBlendFactorOne;
        color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;

        NSError* error = nil;
        owner.PathPipeline = [owner.Device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!owner.PathPipeline)
        {
            const char* detail = error.localizedDescription.UTF8String;
            Log::Error("Metal renderer: path pipeline creation failed: %s", detail ? detail : "unknown Metal error");
            S_FAIL(S("Metal path pipeline creation failed"));
        }
    }
}
