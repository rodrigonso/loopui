#include "loopui/pch.h"
#include "loopui/ui/effects.h"
#include "loopui/ui/settings.h"
#include "loopui/ui/ui.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui_shaders/LoopUIBlur.h"
#include "loopui_shaders/LoopUIFrost.h"
#include "loopui_shaders/LoopUIGrain.h"
#include "loopui_shaders/LoopUILiquidGlass.h"
#include "loopui_shaders/LoopUISolid.h"
#include <iterator>

namespace UI::Effects
{
    namespace
    {
        Renderer::Shader SolidTint(Color tint)
        {
            return Shaders::LoopUISolid({ .color = { tint.R / 255.0f, tint.G / 255.0f, tint.B / 255.0f } });
        }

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

        BlurPlan PlanBlur(f32 physicalSigma, f32 scale)
        {
            constexpr u32 passCounts[] = { 2, 3, 4, 6, 7, 8, 10, 12 };
            const f32 sigma = physicalSigma * scale;
            const f32 variance = fmaxf(1, sigma * sigma);
            for (u32 i = 0;; ++i)
            {
                const u32 n = passCounts[i];
                const f32 maxSpacing = n < 4 ? 0.5f : (n < 8 ? 2.0f / 3.0f : 1.0f);
                const f32 b = (f32)n * (n - 1) / 2;
                const f32 a = b * (2 * n - 1) / 3;
                const f32 c = 0.5f * n - variance;
                if (i + 1 == std::size(passCounts) || (a * maxSpacing + b) * maxSpacing + c >= 0)
                    return { n, (sqrtf(b * b - 4 * a * c) - b) / (2 * a), scale };
            }
        }
    }

    Renderer::Shader Frost()
    {
        const bool dark = Settings::IsEffectiveThemeDark();
        return Frost({
            .TintColor = Theme::GetColor(Theme::ColorToken::SurfaceRaised),
            .TintOpacity = dark ? 0.28f : 0.06f,
            .LuminosityOpacity = dark ? 0.80f : 0.85f,
        });
    }

    Renderer::Shader Frost(const FrostStyle& style)
    {
        const Color tint = style.TintColor;
        if (style.TintOpacity >= 1) return SolidTint(tint);

        const auto plan = PlanBlur(style.BlurSigma * Renderer::GetFrameScale(), 0.25f);
        const u32 finalPass = plan.Passes - 1;
        const f32 alpha = tint.A / 255.0f * style.TintOpacity;
        const f32 opacity = style.LuminosityOpacity.Or(alpha * 0.88f + 0.15f);
        const auto composed = Shaders::LoopUIFrost({
            .tint = { tint.R / 255.0f, tint.G / 255.0f, tint.B / 255.0f, alpha },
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
        const Color tint = style.Tint;
        if (tint.A == 255) return SolidTint(tint);

        auto source = Renderer::ShaderSource();
        if (style.BlurRadius > 0)
        {
            constexpr f32 radiusInSigmas = 2.5f;
            const f32 sigma = style.BlurRadius * Renderer::GetFrameScale() / radiusInSigmas;
            const f32 scale = sigma >= 8 ? 0.25f : sigma >= 4 ? 0.5f : 1.0f;
            const auto plan = PlanBlur(sigma, scale);
            source = plan.Apply(plan.Passes);
        }
        return Shaders::LoopUILiquidGlass({
            .refraction = style.Refraction,
            .highlight = style.Highlight,
            .tint = { tint.R / 255.0f, tint.G / 255.0f, tint.B / 255.0f, tint.A / 255.0f },
            .source = source,
        });
    }
}

namespace UI
{
    void ElementOptionsData::ApplySurfaceBackground()
    {
        const auto appearance = Settings::GetSurfaceAppearance();
        if (appearance == SurfaceAppearance::Solid)
        {
            Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::SurfaceRaised);
            Style.Backdrop = {};
            return;
        }

        Style.BackgroundColor = Color{};
        if (appearance == SurfaceAppearance::Frost)
        {
            Style.Backdrop = Effects::Frost();
            return;
        }

        const bool dark = Settings::IsEffectiveThemeDark();
        Style.Backdrop = Effects::LiquidGlass({
            .Refraction = 12,
            .BlurRadius = 12,
            .Highlight = dark ? 0.65f : 0.45f,
            .Tint = Theme::GetColor(Theme::ColorToken::SurfaceRaised).WithOpacity(dark ? 0.88f : 0.84f),
        });
    }
}
