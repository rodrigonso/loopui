#pragma once

#include "loopui/core/types/basictypes.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/shader_abi.h"

namespace Renderer
{
    LoopUIKawaseParams ComputeKawaseParams(const BlurPlan& plan, u32 allocatedWidth, u32 allocatedHeight, u32 iteration);

    template <typename Dispatch>
    void ForEachBlurPass(const BlurPlan& plan, u32 allocatedWidth, u32 allocatedHeight, Dispatch dispatch)
    {
        for (u32 i = 0; i < plan.Iterations; ++i)
        {
            dispatch(ComputeKawaseParams(plan, allocatedWidth, allocatedHeight, i), (i & 1) == 0);
        }
    }

    constexpr u32 c_noiseTextureDimension = 256;
    void FillNoiseTexture(u8* outPixels, u32 dimension);

    namespace Backend
    {
        bool CanCaptureBackdrop();
    }
}
