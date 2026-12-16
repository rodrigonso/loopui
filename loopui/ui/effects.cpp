#include "loopui/pch.h"
#include "loopui/ui/effects.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui_shaders/LoopUIBlur.h"
#include "loopui_shaders/LoopUIFrost.h"
#include "loopui_shaders/LoopUIGrain.h"
#include "loopui_shaders/LoopUISolid.h"

namespace UI::Effects
{
    namespace
    {
        struct BlurPlan
        {
            u32 Passes;
            f32 Spacing;
        };

        BlurPlan PlanBlur(f32 sigma)
        {
            // Each diagonal tap adds (i * spacing + 0.5)^2 + 0.25 variance per axis.
            // Choose the closest unit-spacing kernel by variance ratio, then solve for spacing.
            const f32 variance = fmaxf(1, sigma * sigma);
            const auto UnitVariance = [](u32 count) { return (f32)count * (2 * count * count + 1) / 6; };
            u32 n = 2;
            while (n < 12 && variance * variance > UnitVariance(n) * UnitVariance(n + 2)) n += 2;

            // Sum the linear and quadratic terms of the per-pass variance.
            const f32 b = (f32)n * (n - 1) / 2;
            const f32 a = b * (2 * n - 1) / 3;
            const f32 c = 0.5f * n - variance;
            return { n, (sqrtf(b * b - 4 * a * c) - b) / (2 * a) };
        }
    }

    Renderer::Shader Frost(const FrostStyle& style)
    {
        const Color tint = style.TintColor;
        const f32 r = tint.R / 255.0f;
        const f32 g = tint.G / 255.0f;
        const f32 b = tint.B / 255.0f;
        if (style.TintOpacity >= 1) return Shaders::LoopUISolid({ .color = { r, g, b } });

        constexpr f32 scale = 0.25f;
        constexpr auto format = Renderer::ShaderFormat::RGBA16Float;
        const auto plan = PlanBlur(style.BlurSigma * Renderer::GetFrameScale() * scale);
        auto input = Renderer::ShaderSource().AtScale(scale).WithFormat(format);
        for (u32 i = 0; i + 1 < plan.Passes; ++i)
            input = Shaders::LoopUIBlur({ .offset = i * plan.Spacing, .source = input }).AtScale(scale).WithFormat(format);

        const f32 alpha = tint.A / 255.0f * style.TintOpacity;
        const f32 opacity = style.LuminosityOpacity.Or(alpha * 0.88f + 0.15f);
        const auto composed = Shaders::LoopUIFrost({
            .tint = { r, g, b, alpha },
            .opacity = fminf(1, fmaxf(0, opacity)),
            .saturation = style.SaturationBoost,
            .offset = (plan.Passes - 1) * plan.Spacing,
            .source = input,
        }).AtScale(scale).WithFormat(format);
        if (style.NoiseStrength == 0) return composed;
        return Shaders::LoopUIGrain({ .strength = style.NoiseStrength, .source = composed });
    }
}
