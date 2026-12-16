#include "loopui/pch.h"
#include "loopui/ui/effects.h"
#include "loopui/ui/ui_internal.h"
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
        Internal::SurfacePresets& Presets()
        {
            S_FAIL_IF(!Internal::g_Context, S("Surface presets require a UI context"));
            return Internal::g_Context->Surfaces;
        }

        bool ValidAmount(f32 value, f32 limit = FLT_MAX) { return value >= 0 && value <= limit; }
        bool ValidOpacity(Opt<f32> value) { return !value || ValidAmount(*value, 1); }

        Color SurfaceTint(Opt<Color> color)
        {
            return color ? *color : Theme::GetColor(Theme::ColorToken::SurfaceRaised);
        }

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

    FrostStyle GetFrostPreset() { return Presets().Frost; }
    LiquidGlassStyle GetLiquidGlassPreset() { return Presets().LiquidGlass; }

    bool SetFrostPreset(const FrostStyle& style)
    {
        if (!ValidOpacity(style.TintOpacity) || !ValidOpacity(style.LuminosityOpacity)
            || !ValidAmount(style.NoiseStrength, 1) || !ValidAmount(style.BlurSigma) || !ValidAmount(style.SaturationBoost))
        {
            Log::Error(S("Frost: expected nonnegative blur and saturation, and opacities and noise in [0, 1]"));
            return false;
        }
        auto& current = Presets().Frost;
        if (current == style) return true;
        current = style;
        RequestNextFrame(FrameReason::Window);
        return true;
    }

    bool SetLiquidGlassPreset(const LiquidGlassStyle& style)
    {
        if (!ValidOpacity(style.TintOpacity) || !ValidAmount(style.Refraction)
            || !ValidAmount(style.BlurRadius) || !ValidAmount(style.Highlight))
        {
            Log::Error(S("Liquid Glass: expected nonnegative refraction, blur and highlight, and tint opacity in [0, 1]"));
            return false;
        }
        auto& current = Presets().LiquidGlass;
        if (current == style) return true;
        current = style;
        RequestNextFrame(FrameReason::Window);
        return true;
    }

    Renderer::Shader Frost(const FrostStyle& style)
    {
        const Color tint = SurfaceTint(style.TintColor);
        const f32 alpha = style.ResolvedTintOpacity();
        if (alpha >= 1) return SolidTint(tint);

        const auto plan = PlanBlur(style.BlurSigma * Renderer::GetFrameScale(), 0.25f);
        const u32 finalPass = plan.Passes - 1;
        const auto composed = Shaders::LoopUIFrost({
            .tint = { tint.R / 255.0f, tint.G / 255.0f, tint.B / 255.0f, alpha },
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
        const Color tint = SurfaceTint(style.TintColor);
        const f32 alpha = style.ResolvedTintOpacity();
        if (alpha >= 1) return SolidTint(tint);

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
            .tint = { tint.R / 255.0f, tint.G / 255.0f, tint.B / 255.0f, alpha },
            .source = source,
        });
    }
}

namespace UI
{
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
        Style.Backdrop = appearance == SurfaceAppearance::Frost
            ? Effects::Frost(Effects::GetFrostPreset())
            : Effects::LiquidGlass(Effects::GetLiquidGlassPreset());
    }
}
