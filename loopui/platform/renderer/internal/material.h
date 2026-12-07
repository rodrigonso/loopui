#pragma once

#include "loopui/core/types/basictypes.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/shader_abi.h"

namespace Renderer
{
    struct BlurPlan
    {
        u32 DownWidth;
        u32 DownHeight;
        u32 Iterations;
        f32 OffsetScale; // pass i taps at i * OffsetScale texels, fitting the blur to the requested sigma
    };

    BlurPlan ComputeBlurPlan(u32 sourceWidth, u32 sourceHeight, f32 blurSigma);

    LoopUIKawaseParams ComputeKawaseParams(const BlurPlan& plan, u32 allocatedWidth, u32 allocatedHeight, u32 iteration);

    LoopUIComposeParams ComputeComposeConstants(const MaterialPassData& pass, const BlurPlan& plan);

    LoopUIDownscaleParams ComputeDownscaleParams(const MaterialPassData& pass, const BlurPlan& plan);

    constexpr u32 c_noiseTextureDimension = 256;
    void FillNoiseTexture(u8* outPixels, u32 dimension);

    namespace Backend
    {
        bool CanCaptureBackdrop();
    }
}
