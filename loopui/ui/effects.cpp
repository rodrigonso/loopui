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

            SurfaceTint(Color color, f32 opacity)
                : R(color.R / 255.0f), G(color.G / 255.0f), B(color.B / 255.0f), A(opacity) {}

            Renderer::Shader Solid() const { return Shaders::LoopUISolid({ .color = { R, G, B } }); }
        };

        Color ResolveTint(Opt<Color> tint)
        {
            return tint ? *tint : Theme::GetColor(Theme::ColorToken::SurfaceRaised);
        }

        struct BlurPlan
        {
            // Blur passes read only RGB and write opaque pixels, so two alpha bits suffice.
            static constexpr auto c_format = Renderer::ShaderFormat::RGB10A2;

            u32 Passes;
            f32 Spacing;
            f32 Scale;
            f32 FirstOffset = 0;

            f32 Offset(u32 pass) const { return FirstOffset + pass * Spacing; }

            Renderer::ShaderInput Capture() const
            {
                return Renderer::ShaderSource().AtScale(Scale).WithFormat(c_format);
            }

            Renderer::ShaderInput Filter(Renderer::ShaderInput input, f32 offset) const
            {
                return Shaders::LoopUIBlur({ .offset = offset, .source = input }).AtScale(Scale).WithFormat(c_format);
            }

            Renderer::ShaderInput Apply(Renderer::ShaderInput input, u32 first, u32 end) const
            {
                for (u32 i = first; i < end; ++i) input = Filter(input, Offset(i));
                return input;
            }
        };

        BlurPlan PlanKawase(f32 variance, f32 scale)
        {
            constexpr u32 passCounts[] = { 2, 3, 4, 6, 7, 8, 10, 12 };
            variance = fmaxf(1, variance);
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

        BlurPlan PlanGlassBlur(f32 physicalSigma)
        {
            // Keep the working sigma within a two-pass kernel until the 4:1 limit.
            constexpr f32 targetSigma = 1.25f;
            if (physicalSigma <= targetSigma) return PlanKawase(physicalSigma * physicalSigma, 1);
            const f32 scale = fmaxf(0.25f, targetSigma / physicalSigma);
            const f32 sigma = physicalSigma * scale;
            // Box filtering and bilinear reconstruction contribute about 1/12 + 1/6
            // texel squared per axis at the reduced resolution.
            const f32 variance = sigma * sigma - 0.25f;
            if (variance > 2) return PlanKawase(variance, scale);

            // Bilinear variance grows linearly between texel centers. Beyond tap
            // distances (0.5, 1), widening both by delta adds (1 + 3) * delta.
            const f32 first = fmaxf(0, variance - 1.5f) * 0.25f;
            return { 2, fminf(0.5f, variance - 1), scale, first };
        }

        f32 InteriorSigma(f32 base, f32 shortSide)
        {
            constexpr f32 start = 64, end = 256;
            const f32 t = fminf(1, fmaxf(0, (shortSide - start) / (end - start)));
            const f32 increase = fminf(5.0f, 2.0f * base);
            return base + increase * t * t * (3.0f - 2.0f * t);
        }

        Renderer::Shader BuildGlass(const LiquidGlassStyle& style, SurfaceTint tint, f32 textContrast, f32 interiorSigma)
        {
            constexpr f32 maxTravel = 1.607214f;
            const auto sharp = Renderer::ShaderSource();
            Shaders::LoopUILiquidGlassParams glass = {
                .travel = maxTravel * style.Refraction,
                .highlight = style.Highlight,
                .blurSigma = style.BlurSigma,
                .textContrast = textContrast,
                .tint = { tint.R, tint.G, tint.B, tint.A },
                .sharp = sharp, .soft = sharp, .diffuse = sharp,
            };
            if (interiorSigma == 0) return Shaders::LoopUILiquidGlass(glass);

            const auto plan = PlanGlassBlur(interiorSigma * Renderer::GetFrameScale());
            if (style.Refraction == 0)
            {
                glass.diffuse = plan.Apply(plan.Capture(), 0, plan.Passes);
                glass.sharp = glass.soft = glass.diffuse;
            }
            else
            {
                const auto source = plan.Scale < 1 ? plan.Filter(sharp, -0.25f) : sharp;
                const u32 halfway = plan.Passes / 2;
                glass.soft = plan.Apply(source, 0, halfway);
                glass.diffuse = plan.Apply(glass.soft, halfway, plan.Passes);
            }
            return Shaders::LoopUILiquidGlass(glass);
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
        const SurfaceTint tint(ResolveTint(style.TintColor), style.ResolvedTintOpacity());
        if (tint.A >= 1) return tint.Solid();

        constexpr f32 scale = 0.25f;
        const f32 sigma = style.BlurSigma * Renderer::GetFrameScale() * scale;
        const auto plan = PlanKawase(sigma * sigma, scale);
        const u32 finalPass = plan.Passes - 1;
        const auto composed = Shaders::LoopUIFrost({
            .tint = { tint.R, tint.G, tint.B, tint.A },
            .opacity = fminf(1, fmaxf(0, style.ResolvedLuminosityOpacity())),
            .saturation = style.SaturationBoost,
            .offset = plan.Offset(finalPass),
            .source = plan.Apply(plan.Capture(), 0, finalPass),
        }).AtScale(plan.Scale).WithFormat(BlurPlan::c_format);
        if (style.NoiseStrength == 0) return composed;
        return Shaders::LoopUIGrain({ .strength = style.NoiseStrength, .source = composed });
    }

    Renderer::Shader LiquidGlass(const LiquidGlassStyle& style)
    {
        if (!Internal::ValidatePreset(style)) return {};
        const Color color = ResolveTint(style.TintColor);
        const SurfaceTint tint(color, style.TintOpacity);
        if (tint.A >= 1) return tint.Solid();

        const f32 textContrast = style.TintColor ? 0 :
            (Theme::GetColor(Theme::ColorToken::Text).Luminance() - color.Luminance()) / 255.0f;
        if (style.BlurSigma == 0 || style.Refraction == 0) return BuildGlass(style, tint, textContrast, style.BlurSigma);
        return Renderer::Internal::MakeSizedShader([style, tint, textContrast](f32 width, f32 height) {
            return BuildGlass(style, tint, textContrast, InteriorSigma(style.BlurSigma, fminf(width, height)));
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
