#include "loopui/pch.h"
#include "loopui/ui/effects.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui_shaders/LoopUIBlur.h"
#include "loopui_shaders/LoopUIFrost.h"
#include "loopui_shaders/LoopUIGrain.h"
#include "loopui_shaders/LoopUILiquidGlass.h"
#include "loopui_shaders/LoopUISolid.h"

namespace UI::Effects
{
    namespace
    {
        struct BlurPlan
        {
            u32 Passes;
            f32 Spacing;
            f32 Scale;

            Renderer::ShaderInput Apply(u32 count) const
            {
                constexpr auto format = Renderer::ShaderFormat::RGBA16Float;
                auto input = Renderer::ShaderSource().AtScale(Scale).WithFormat(format);
                for (u32 i = 0; i < count; ++i)
                    input = Shaders::LoopUIBlur({ .offset = i * Spacing, .source = input }).AtScale(Scale).WithFormat(format);
                return input;
            }
        };

        u32 BlurPassCount(f32 variance)
        {
            constexpr f32 twoPassHalfStepVariance = 1.75f;
            constexpr f32 threePassHalfStepVariance = 4.25f;
            if (variance <= twoPassHalfStepVariance) return 2;
            if (variance <= threePassHalfStepVariance) return 3;

            const auto UnitVariance = [](u32 count) { return (f32)count * (2 * count * count + 1) / 6; };
            u32 n = 4;
            while (n < 12 && variance * variance > UnitVariance(n) * UnitVariance(n + 2)) n += 2;
            return n;
        }

        BlurPlan PlanBlur(f32 physicalSigma, f32 scale)
        {
            const f32 sigma = physicalSigma * scale;
            const f32 variance = fmaxf(1, sigma * sigma);
            const u32 n = BlurPassCount(variance);
            const f32 b = (f32)n * (n - 1) / 2;
            const f32 a = b * (2 * n - 1) / 3;
            const f32 c = 0.5f * n - variance;
            return { n, (sqrtf(b * b - 4 * a * c) - b) / (2 * a), scale };
        }
    }

    Renderer::Shader Frost(const FrostStyle& style)
    {
        const Color tint = style.TintColor;
        const f32 r = tint.R / 255.0f;
        const f32 g = tint.G / 255.0f;
        const f32 b = tint.B / 255.0f;
        if (style.TintOpacity >= 1) return Shaders::LoopUISolid({ .color = { r, g, b } });

        const auto plan = PlanBlur(style.BlurSigma * Renderer::GetFrameScale(), 0.25f);
        const u32 finalPass = plan.Passes - 1;
        const f32 alpha = tint.A / 255.0f * style.TintOpacity;
        const f32 opacity = style.LuminosityOpacity.Or(alpha * 0.88f + 0.15f);
        const auto composed = Shaders::LoopUIFrost({
            .tint = { r, g, b, alpha },
            .opacity = fminf(1, fmaxf(0, opacity)),
            .saturation = style.SaturationBoost,
            .offset = finalPass * plan.Spacing,
            .source = plan.Apply(finalPass),
        }).AtScale(plan.Scale).WithFormat(Renderer::ShaderFormat::RGBA16Float);
        if (style.NoiseStrength == 0) return composed;
        return Shaders::LoopUIGrain({ .strength = style.NoiseStrength, .source = composed });
    }

    Renderer::Shader LiquidGlass(const LiquidGlassStyle& style)
    {
        auto source = Renderer::ShaderSource();
        if (style.BlurRadius > 0)
        {
            constexpr f32 radiusInSigmas = 2.5f;
            const f32 sigma = style.BlurRadius * Renderer::GetFrameScale() / radiusInSigmas;
            const f32 scale = sigma >= 8 ? 0.25f : sigma >= 4 ? 0.5f : 1.0f;
            const auto plan = PlanBlur(sigma, scale);
            source = plan.Apply(plan.Passes);
        }
        return Shaders::LoopUILiquidGlass({ .refraction = style.Refraction, .highlight = style.Highlight, .source = source });
    }
}
