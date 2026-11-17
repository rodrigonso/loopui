#include "loopui/pch.h"
#include "loopui/platform/renderer/material.h"

#include "loopui/core/utils.h"
#include "loopui/platform/renderer/renderer.h"

namespace Renderer
{
    BlurPlan ComputeBlurPlan(u32 sourceWidth, u32 sourceHeight, f32 blurSigma)
    {
        BlurPlan plan = {};
        plan.DownWidth = (sourceWidth + 3) / 4;
        plan.DownHeight = (sourceHeight + 3) / 4;

        // Kawase approximates a Gaussian by iteration count, not kernel width. Four is
        // the fewest that stops looking like a box blur; past eight nothing changes.
        f32 sigmaQuarterResolution = blurSigma * 0.25f;
        u32 iterations = (u32)max(4.0f, min(8.0f, roundf(sigmaQuarterResolution * 0.7f)));
        // The chain ping-pongs, so an odd count ends in the buffer compose does not read.
        if (iterations & 1) iterations++;
        plan.Iterations = iterations;

        return plan;
    }

    LoopUIKawaseParams ComputeKawaseParams(const BlurPlan& plan, u32 allocatedWidth, u32 allocatedHeight, u32 iteration)
    {
        // Normalized sampling resolves against the allocated texture, which is
        // >= the content region (grow-on-demand + shrink hysteresis). Deriving
        // the texel size from the content size instead would scale every tap by
        // allocDim/contentDim — compounded over the ping-pong iterations — and
        // pull in the stale pixels outside the content region.
        u32 allocW = max(1u, allocatedWidth);
        u32 allocH = max(1u, allocatedHeight);

        LoopUIKawaseParams params = {};
        params.TexelW = 1.0f / (f32)allocW;
        params.TexelH = 1.0f / (f32)allocH;
        params.TextureW = (i32)plan.DownWidth;
        params.TextureH = (i32)plan.DownHeight;
        params.Offset = (f32)iteration;
        params.ContentUVMaxX = ((f32)plan.DownWidth - 0.5f) / (f32)allocW;
        params.ContentUVMaxY = ((f32)plan.DownHeight - 0.5f) / (f32)allocH;
        return params;
    }

    LoopUIComposeParams ComputeComposeConstants(const MaterialPassData& pass, const BlurPlan& plan)
    {
        f32 tintAlpha = (pass.TintColor.A / 255.0f) * pass.TintOpacity;
        f32 r = pass.TintColor.R / 255.0f;
        f32 g = pass.TintColor.G / 255.0f;
        f32 b = pass.TintColor.B / 255.0f;

        // WinUI's acrylic recipe: a luminosity layer at the tint's HSL lightness sits
        // under the tint, keeping a saturated tint from going muddy over a dark
        // backdrop.
        f32 luminosityL = 0.5f * (max(max(r, g), b) + min(min(r, g), b));

        LoopUIComposeParams params = {};
        params.TintR = r;
        params.TintG = g;
        params.TintB = b;
        params.EffectiveTintOpacity = tintAlpha;
        params.LuminosityL = luminosityL;
        params.LuminosityOpacity = pass.LuminosityOpacity;
        params.SaturationBoost = pass.SaturationBoost;
        params.TextureW = (i32)plan.DownWidth;
        params.TextureH = (i32)plan.DownHeight;
        return params;
    }

    LoopUIDownscaleParams ComputeDownscaleParams(const MaterialPassData& pass, const BlurPlan& plan)
    {
        LoopUIDownscaleParams params = {};
        params.SourceW = (i32)pass.SrcW;
        params.SourceH = (i32)pass.SrcH;
        params.DestinationW = (i32)plan.DownWidth;
        params.DestinationH = (i32)plan.DownHeight;
        return params;
    }

    void DrawMaterial(Rect32 rect, const MaterialStyle& desc, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        Color tintColor = desc.TintColor;
        f32 tintOpacity = desc.TintOpacity;

        // Opaque tint fast path: backdrop would be invisible anyway.
        if (tintOpacity >= 1.0f)
        {
            FillRect(rect, Color(tintColor.R, tintColor.G, tintColor.B, 255), crTL, crTR, crBR, crBL);
            return;
        }

        // Unset, WinUI maps the tint opacity onto 0.15..1.03, so a near-transparent tint
        // still reads as frosted rather than clear glass.
        const f32 luminosityOpacity = desc.LuminosityOpacity
                                          ? min(max(*desc.LuminosityOpacity, 0.0f), 1.0f)
                                          : min(1.0f, (tintColor.A / 255.0f) * tintOpacity * 0.88f + 0.15f);

        if (!Backend::CanCaptureBackdrop())
        {
            // As opaque as the luminosity layer with the tint over it, which a clear tint alone is not.
            const f32 coverage = 1.0f - (1.0f - luminosityOpacity) * (1.0f - tintOpacity);
            FillRect(rect, Color(tintColor.R, tintColor.G, tintColor.B, (u8)(coverage * 255)), crTL, crTR, crBR, crBL);
            return;
        }

        f32 dpi = g_frameState->DpiScale;

        // Apply CurrentTransform then DPI to get the actual screen-space rect.
        f32 txX, txY, txW, txH;
        TransformRect((f32)rect.Left, (f32)rect.Top, (f32)(rect.Right - rect.Left), (f32)(rect.Bottom - rect.Top),
            g_frameState->CurrentTransform, txX, txY, txW, txH);

        f32 quadX = txX * dpi;
        f32 quadY = txY * dpi;
        f32 quadW = txW * dpi;
        f32 quadH = txH * dpi;
        if (quadW <= 0.0f || quadH <= 0.0f) return;
        if (!PhysicalRectIntersectsCurrentClip(quadX, quadY, quadW, quadH)) return;

        // Clamp the source-copy region to the frame bounds so the backdrop copy
        // never reads out of range.
        Size32 vp = g_frameState->CurrentFrameSize;
        i32 srcLeft = max(0, (i32)floorf(quadX));
        i32 srcTop = max(0, (i32)floorf(quadY));
        i32 srcRight = min((i32)vp.Width, (i32)ceilf(quadX + quadW));
        i32 srcBottom = min((i32)vp.Height, (i32)ceilf(quadY + quadH));
        if (srcRight <= srcLeft || srcBottom <= srcTop) return;

        MaterialPassData pass = {};
        pass.SrcX = (u32)srcLeft;
        pass.SrcY = (u32)srcTop;
        pass.SrcW = (u32)(srcRight - srcLeft);
        pass.SrcH = (u32)(srcBottom - srcTop);
        pass.TintColor = tintColor;
        pass.TintOpacity = tintOpacity;
        pass.LuminosityOpacity = luminosityOpacity;
        pass.BlurSigma = desc.BlurSigma * dpi;
        pass.SaturationBoost = desc.SaturationBoost;

        // The composite samples the blurred region at the quarter resolution the blur
        // ran at: Tex carries the quad's offset into the region and the scale down to it.
        const BlurPlan plan = ComputeBlurPlan(pass.SrcW, pass.SrcH, pass.BlurSigma);
        DrawInstance* inst = DrawListPushMaterial(pass);
        inst->PosX = quadX;
        inst->PosY = quadY;
        inst->SizeW = quadW;
        inst->SizeH = quadH;
        inst->TexX = quadX - (f32)srcLeft;
        inst->TexY = quadY - (f32)srcTop;
        inst->TexW = (f32)plan.DownWidth / (f32)pass.SrcW;
        inst->TexH = (f32)plan.DownHeight / (f32)pass.SrcH;
        inst->Color = PackPremulColor(Color(255, 255, 255, 255), g_frameState->CurrentOpacity);
        inst->BorderThickness = desc.NoiseStrength;

        // fabsf: a flip makes M11 negative, and a negative radius turns the corner inside out.
        const f32 crScale = dpi * fabsf(g_frameState->CurrentTransform.M11);
        const f32 limit = 0.5f * min(quadW, quadH);
        inst->CornerRadii[0] = min((f32)crTL * crScale, limit);
        inst->CornerRadii[1] = min((f32)crTR * crScale, limit);
        inst->CornerRadii[2] = min((f32)crBR * crScale, limit);
        inst->CornerRadii[3] = min((f32)crBL * crScale, limit);
    }
}
