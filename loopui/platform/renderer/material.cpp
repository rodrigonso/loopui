#include "loopui/pch.h"
#include "loopui/platform/renderer/material.h"

#include "loopui/core/utils.h"
#include "loopui/platform/renderer/renderer.h"

#include <float.h>

namespace Renderer
{
    namespace
    {
        // Pass i of the Kawase blur averages four bilinear taps at (i * scale + 0.5) texels on each
        // diagonal, adding (i * scale + 0.5)^2 + 0.25 to the variance along each axis.
        f32 KawaseVariance(u32 iterations, f32 scale)
        {
            f32 variance = 0.0f;
            for (u32 i = 0; i < iterations; i++)
            {
                const f32 offset = (f32)i * scale + 0.5f;
                variance += offset * offset + 0.25f;
            }
            return variance;
        }
    }

    BlurPlan ComputeBlurPlan(u32 sourceWidth, u32 sourceHeight, f32 blurSigma)
    {
        BlurPlan plan = {};
        plan.DownWidth = (sourceWidth + 3) / 4;
        plan.DownHeight = (sourceHeight + 3) / 4;

        // The passes ping-pong and the compose reads the ping texture, so the count is even. Take the
        // count whose plain offsets come nearest the requested variance, then stretch or shrink the
        // offsets to meet it, so the blur follows the sigma and the display scale.
        const f32 sigmaQuarterResolution = blurSigma * 0.25f;
        const f32 targetVariance = max(KawaseVariance(2, 0.0f), sigmaQuarterResolution * sigmaQuarterResolution);
        u32 iterations = 2;
        f32 bestError = FLT_MAX;
        for (u32 n = 2; n <= 12; n += 2)
        {
            const f32 error = fabsf(logf(KawaseVariance(n, 1.0f) / targetVariance));
            if (error < bestError)
            {
                bestError = error;
                iterations = n;
            }
        }
        plan.Iterations = iterations;

        // Solve KawaseVariance(n, s) = target: a s^2 + b s + c = 0.
        f32 a = 0.0f, b = 0.0f;
        for (u32 i = 0; i < iterations; i++)
        {
            a += (f32)(i * i);
            b += (f32)i;
        }
        const f32 c = KawaseVariance(iterations, 0.0f) - targetVariance;
        plan.OffsetScale = max(0.0f, (-b + sqrtf(max(0.0f, b * b - 4.0f * a * c))) / (2.0f * a));

        return plan;
    }

    LoopUIKawaseParams ComputeKawaseParams(const BlurPlan& plan, u32 allocatedWidth, u32 allocatedHeight, u32 iteration)
    {
        u32 allocW = max(1u, allocatedWidth);
        u32 allocH = max(1u, allocatedHeight);

        LoopUIKawaseParams params = {};
        params.TexelW = 1.0f / (f32)allocW;
        params.TexelH = 1.0f / (f32)allocH;
        params.TextureW = (i32)plan.DownWidth;
        params.TextureH = (i32)plan.DownHeight;
        params.Offset = (f32)iteration * plan.OffsetScale;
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

        // W3C luminosity, as the compose shaders' blend modes measure it.
        f32 tintLuminosity = 0.3f * r + 0.59f * g + 0.11f * b;

        LoopUIComposeParams params = {};
        params.TintR = r;
        params.TintG = g;
        params.TintB = b;
        params.EffectiveTintOpacity = tintAlpha;
        params.TintLuminosity = tintLuminosity;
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

    void FillNoiseTexture(u8* outPixels, u32 dimension)
    {
        u32 rngState = 0x9E3779B9u;
        auto NextRand = [&rngState]() -> f32
        {
            rngState ^= rngState << 13;
            rngState ^= rngState >> 17;
            rngState ^= rngState << 5;
            return (f32)(rngState & 0xFFFFFFu) / (f32)0xFFFFFFu;
        };

        const u32 count = dimension * dimension;
        for (u32 i = 0; i < count; i++)
        {
            const f32 avg = (NextRand() + NextRand() + NextRand() + NextRand()) * 0.25f;
            const i32 quantized = (i32)(avg * 255.0f + 0.5f);
            outPixels[i] = (u8)(quantized < 0 ? 0 : (quantized > 255 ? 255 : quantized));
        }
    }

    void DrawMaterial(Rect32 rect, const MaterialStyle& desc, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        Color tintColor = desc.TintColor;
        f32 tintOpacity = desc.TintOpacity;

        if (tintOpacity >= 1.0f)
        {
            FillRect(rect, Color(tintColor.R, tintColor.G, tintColor.B, 255), crTL, crTR, crBR, crBL);
            return;
        }

        const f32 luminosityOpacity = desc.LuminosityOpacity
                                          ? min(max(*desc.LuminosityOpacity, 0.0f), 1.0f)
                                          : min(1.0f, (tintColor.A / 255.0f) * tintOpacity * 0.88f + 0.15f);

        if (!Backend::CanCaptureBackdrop())
        {
            const f32 coverage = 1.0f - (1.0f - luminosityOpacity) * (1.0f - tintOpacity);
            FillRect(rect, Color(tintColor.R, tintColor.G, tintColor.B, (u8)(coverage * 255)), crTL, crTR, crBR, crBL);
            return;
        }

        f32 dpi = g_frameState->DpiScale;

        f32 txX, txY, txW, txH;
        TransformRect((f32)rect.Left, (f32)rect.Top, (f32)(rect.Right - rect.Left), (f32)(rect.Bottom - rect.Top),
            g_frameState->CurrentTransform, txX, txY, txW, txH);

        f32 quadX = txX * dpi;
        f32 quadY = txY * dpi;
        f32 quadW = txW * dpi;
        f32 quadH = txH * dpi;
        if (quadW <= 0.0f || quadH <= 0.0f) return;
        if (!PhysicalRectIntersectsCurrentClip(quadX, quadY, quadW, quadH)) return;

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
        inst->ClipIndex = DrawListResolveClip(quadX, quadY, quadW, quadH);

        const f32 crScale = dpi * fabsf(g_frameState->CurrentTransform.M11);
        const f32 limit = 0.5f * min(quadW, quadH);
        inst->CornerRadii[0] = min((f32)crTL * crScale, limit);
        inst->CornerRadii[1] = min((f32)crTR * crScale, limit);
        inst->CornerRadii[2] = min((f32)crBR * crScale, limit);
        inst->CornerRadii[3] = min((f32)crBL * crScale, limit);
    }
}
