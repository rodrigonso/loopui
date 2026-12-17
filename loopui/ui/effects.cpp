#include "loopui/pch.h"
#include "loopui/ui/effects_internal.h"
#include "loopui/ui/settings.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui_shaders/LoopUIBlur.h"
#include "loopui_shaders/LoopUIFrost.h"
#include "loopui_shaders/LoopUIGrain.h"
#include "loopui_shaders/LoopUILiquidGlass.h"
#include "loopui_shaders/LoopUISolid.h"
#include <float.h>
#include <iterator>

namespace UI::Effects
{
    namespace
    {
        bool ValidAmount(f32 value, f32 limit = FLT_MAX) { return value >= 0 && value <= limit; }
        bool ValidOpacity(Opt<f32> value) { return !value || ValidAmount(*value, 1); }

        struct SurfaceTint
        {
            f32 R, G, B, A;

            Renderer::Shader Solid() const { return Shaders::LoopUISolid({ .color = { R, G, B } }); }
        };

        template <typename Style>
        SurfaceTint ResolveTint(const Style& style)
        {
            const Color color = style.TintColor ? *style.TintColor : Theme::GetColor(Theme::ColorToken::SurfaceRaised);
            return { color.R / 255.0f, color.G / 255.0f, color.B / 255.0f, style.ResolvedTintOpacity() };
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
                // Kawase passes at offsets i*s give a total variance of a*s^2 + b*s + n/2.
                const f32 b = (f32)n * (n - 1) / 2;
                const f32 a = b * (2 * n - 1) / 3;
                const f32 c = 0.5f * n - variance;
                const f32 maxSpacing = n < 4 ? 0.5f : n < 8 ? 2.0f / 3.0f : 1.0f;
                const bool fits = (a * maxSpacing + b) * maxSpacing + c >= 0;
                if (fits || i + 1 == std::size(passCounts))
                    return { n, (sqrtf(b * b - 4 * a * c) - b) / (2 * a), scale };
            }
        }

        Renderer::ShaderInput GlassSource(f32 radius)
        {
            if (!(radius > 0)) return Renderer::ShaderSource();
            constexpr f32 radiusInSigmas = 2.5f;
            const f32 sigma = radius * Renderer::GetFrameScale() / radiusInSigmas;
            const f32 scale = sigma >= 8 ? 0.25f : sigma >= 4 ? 0.5f : 1.0f;
            const auto plan = PlanBlur(sigma, scale);
            return plan.Apply(plan.Passes);
        }
    }

    bool Internal::ValidatePreset(const WindowBackdropStyle& style)
    {
        if (ValidOpacity(style.TintOpacity)) return true;
        Log::Error(S("Window backdrop: expected tint opacity in [0, 1]"));
        return false;
    }

    bool Internal::ValidatePreset(const FrostStyle& style)
    {
        if (!ValidOpacity(style.TintOpacity) || !ValidOpacity(style.LuminosityOpacity)
            || !ValidAmount(style.NoiseStrength, 1) || !ValidAmount(style.BlurSigma) || !ValidAmount(style.SaturationBoost))
        {
            Log::Error(S("Frost: expected nonnegative blur and saturation, and opacities and noise in [0, 1]"));
            return false;
        }
        return true;
    }

    bool Internal::ValidatePreset(const LiquidGlassStyle& style)
    {
        if (!ValidOpacity(style.TintOpacity) || !ValidAmount(style.Refraction)
            || !ValidAmount(style.BlurRadius) || !ValidAmount(style.Highlight))
        {
            Log::Error(S("Liquid Glass: expected nonnegative refraction, blur and highlight, and tint opacity in [0, 1]"));
            return false;
        }
        return true;
    }

    Renderer::Shader Frost(const FrostStyle& style)
    {
        const auto tint = ResolveTint(style);
        if (tint.A >= 1) return tint.Solid();

        const auto plan = PlanBlur(style.BlurSigma * Renderer::GetFrameScale(), 0.25f);
        const u32 finalPass = plan.Passes - 1;
        const auto composed = Shaders::LoopUIFrost({
            .tint = { tint.R, tint.G, tint.B, tint.A },
            .opacity = fminf(1, fmaxf(0, style.ResolvedLuminosityOpacity())),
            .saturation = style.SaturationBoost,
            .offset = finalPass * plan.Spacing,
            .source = plan.Apply(finalPass),
        }).AtScale(plan.Scale).WithFormat(Renderer::ShaderFormat::RGBA16Float);
        if (style.NoiseStrength == 0) return composed;
        return Shaders::LoopUIGrain({ .strength = style.NoiseStrength, .source = composed });
    }

    Renderer::Shader LiquidGlass(const LiquidGlassStyle& style)
    {
        const auto tint = ResolveTint(style);
        if (tint.A >= 1) return tint.Solid();

        return Shaders::LoopUILiquidGlass({
            .refraction = style.Refraction,
            .highlight = style.Highlight,
            .tint = { tint.R, tint.G, tint.B, tint.A },
            .source = GlassSource(style.BlurRadius),
        });
    }
}

namespace UI
{
    f32 WindowBackdropStyle::ResolvedTintOpacity(WindowBackdrop backdrop) const
    {
        if (TintOpacity) return *TintOpacity;
        if (S_PLATFORM_MACOS && backdrop == WindowBackdrop::Subtle) return Settings::IsEffectiveThemeDark() ? 0.50f : 0.60f;
        if (S_PLATFORM_MACOS && backdrop == WindowBackdrop::Layered) return Settings::IsEffectiveThemeDark() ? 0.25f : 0.30f;
        return 0;
    }

    f32 FrostStyle::ResolvedTintOpacity() const
    {
        if (TintOpacity) return *TintOpacity;
        return Settings::IsEffectiveThemeDark() ? 0.28f : 0.06f;
    }

    f32 FrostStyle::ResolvedLuminosityOpacity() const
    {
        if (LuminosityOpacity) return *LuminosityOpacity;
        return Settings::IsEffectiveThemeDark() ? 0.80f : 0.85f;
    }

    f32 LiquidGlassStyle::ResolvedTintOpacity() const
    {
        if (TintOpacity) return *TintOpacity;
        return Settings::IsEffectiveThemeDark() ? 0.45f : 0.40f;
    }
}
