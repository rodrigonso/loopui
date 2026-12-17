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

        SurfaceTint ResolveTint(Opt<Color> tint, f32 opacity)
        {
            const Color color = tint ? *tint : Theme::GetColor(Theme::ColorToken::SurfaceRaised);
            return { color.R / 255.0f, color.G / 255.0f, color.B / 255.0f, opacity };
        }

        struct BlurPlan
        {
            u32 Passes;
            f32 Spacing;
            f32 Scale;

            Renderer::ShaderInput Capture() const
            {
                return Renderer::ShaderSource().AtScale(Scale).WithFormat(Renderer::ShaderFormat::RGBA16Float);
            }

            Renderer::ShaderInput Apply(Renderer::ShaderInput input, u32 first, u32 end) const
            {
                constexpr auto format = Renderer::ShaderFormat::RGBA16Float;
                for (u32 i = first; i < end; ++i)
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

        struct GlassInputs
        {
            Renderer::ShaderInput Sharp, Soft, Diffuse;
        };

        GlassInputs BuildGlassInputs(const LiquidGlassStyle& style)
        {
            const auto sharp = Renderer::ShaderSource();
            if (style.BlurSigma == 0) return { sharp, sharp, sharp };

            const f32 sigma = style.BlurSigma * Renderer::GetFrameScale();
            const f32 scale = sigma >= 8 ? 0.25f : sigma >= 4 ? 0.5f : 1.0f;
            const auto plan = PlanBlur(sigma, scale);
            if (style.Refraction == 0)
            {
                const auto diffuse = plan.Apply(plan.Capture(), 0, plan.Passes);
                return { diffuse, diffuse, diffuse };
            }

            auto source = sharp;
            if (scale == 0.25f)
                source = Shaders::LoopUIBlur({ .offset = -0.25f, .source = sharp })
                    .AtScale(scale).WithFormat(Renderer::ShaderFormat::RGBA16Float);

            const u32 halfway = plan.Passes / 2;
            const auto soft = plan.Apply(source, 0, halfway);
            return { sharp, soft, plan.Apply(soft, halfway, plan.Passes) };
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
        if (!ValidAmount(style.TintOpacity, 1) || !ValidAmount(style.Refraction, 1)
            || !ValidAmount(style.BlurSigma) || !ValidAmount(style.Highlight, 2))
        {
            Log::Error(S("Liquid Glass: expected tint opacity and refraction in [0, 1], highlight in [0, 2] and nonnegative blur sigma"));
            return false;
        }
        return true;
    }

    Renderer::Shader Frost(const FrostStyle& style)
    {
        const auto tint = ResolveTint(style.TintColor, style.ResolvedTintOpacity());
        if (tint.A >= 1) return tint.Solid();

        const auto plan = PlanBlur(style.BlurSigma * Renderer::GetFrameScale(), 0.25f);
        const u32 finalPass = plan.Passes - 1;
        const auto composed = Shaders::LoopUIFrost({
            .tint = { tint.R, tint.G, tint.B, tint.A },
            .opacity = fminf(1, fmaxf(0, style.ResolvedLuminosityOpacity())),
            .saturation = style.SaturationBoost,
            .offset = finalPass * plan.Spacing,
            .source = plan.Apply(plan.Capture(), 0, finalPass),
        }).AtScale(plan.Scale).WithFormat(Renderer::ShaderFormat::RGBA16Float);
        if (style.NoiseStrength == 0) return composed;
        return Shaders::LoopUIGrain({ .strength = style.NoiseStrength, .source = composed });
    }

    Renderer::Shader LiquidGlass(const LiquidGlassStyle& style)
    {
        if (!Internal::ValidatePreset(style)) return {};
        const auto tint = ResolveTint(style.TintColor, style.TintOpacity);
        if (tint.A >= 1) return tint.Solid();

        constexpr f32 maxTravel = 1.607214f;
        const auto inputs = BuildGlassInputs(style);
        return Shaders::LoopUILiquidGlass({
            .travel = maxTravel * style.Refraction,
            .highlight = style.Highlight,
            .reflection = 0.55f * fminf(style.Highlight, 1.0f),
            .diffusion = tint.A * fminf(style.BlurSigma / 8.0f, 1.0f),
            .blendFocus = style.BlurSigma > 0 && style.Refraction > 0,
            .tint = { tint.R, tint.G, tint.B, tint.A },
            .sharp = inputs.Sharp,
            .soft = inputs.Soft,
            .diffuse = inputs.Diffuse,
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
}
