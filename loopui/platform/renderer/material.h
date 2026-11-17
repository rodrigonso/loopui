#pragma once

// The acrylic material: what to blur, how hard, and what to tint it with.
//
// The policy — downscale factor, Kawase iteration count and offsets, and the WinUI
// luminosity/tint math — is arithmetic and lives here. Each backend keeps only the
// compute dispatch, and dispatches the numbers this file produced.
//
// The parameter blocks are the shared ABI structs, not a third copy of the layout:
// the compute shaders on both platforms already read exactly these bytes.

#include "loopui/core/types/basictypes.h"
#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/shader_abi.h"

namespace Renderer
{
    struct BlurPlan
    {
        u32 DownWidth; // quarter-resolution target, rounded up
        u32 DownHeight;
        u32 Iterations; // always even, so the chain ends in the same buffer
    };

    BlurPlan ComputeBlurPlan(u32 sourceWidth, u32 sourceHeight, f32 blurSigma);

    // allocatedWidth/Height are the texture's real dimensions, which are >= the
    // content region; normalized sampling resolves against those, not the content.
    LoopUIKawaseParams ComputeKawaseParams(const BlurPlan& plan, u32 allocatedWidth, u32 allocatedHeight, u32 iteration);

    LoopUIComposeParams ComputeComposeConstants(const MaterialPassData& pass, const BlurPlan& plan);

    LoopUIDownscaleParams ComputeDownscaleParams(const MaterialPassData& pass, const BlurPlan& plan);

    namespace Backend
    {
        // False when there is no surface to read a backdrop from; DrawMaterial then
        // falls back to a flat tint.
        bool CanCaptureBackdrop();
    }
}
