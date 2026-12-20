#include "loopui/pch.h"
#include "loopui/ui/materials_internal.h"
#include "loopui/ui/settings.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/renderer/shader_internal.h"
#include "loopui_shaders/LoopUIBlur.h"
#include "loopui_shaders/LoopUIDownsample.h"
#include "loopui_shaders/LoopUIFrost.h"
#include "loopui_shaders/LoopUIGlass.h"
#include "loopui_shaders/LoopUIGlassInk.h"
#include "loopui_shaders/LoopUIGrain.h"
#include "loopui_shaders/LoopUISolid.h"
#include "loopui_shaders/LoopUIWideBlur.h"
#include <float.h>
#include <iterator>

namespace UI::Materials
{
    namespace
    {
        constexpr Internal::Presets c_defaults = {};

        bool ValidAmount(f32 value, f32 limit = FLT_MAX) { return value >= 0 && value <= limit; }
        bool ValidOpacity(Opt<f32> value) { return !value || ValidAmount(*value, 1); }

        bool ValidateStyle(const FrostStyle& style)
        {
            if (ValidOpacity(style.TintOpacity) && ValidOpacity(style.LuminosityOpacity)
                && ValidAmount(style.NoiseStrength, 1) && ValidAmount(style.BlurSigma) && ValidAmount(style.SaturationBoost))
                return true;
            Log::Error(S("Frost: expected nonnegative blur and saturation, and opacities and noise in [0, 1]"));
            return false;
        }

        bool ValidateStyle(const GlassStyle& style)
        {
            if (style.Optics != GlassOptics::Regular && style.Optics != GlassOptics::Clear)
            {
                Log::Error(S("Glass: expected Regular or Clear optics"));
                return false;
            }
            if (ValidAmount(style.TintOpacity, 1) && ValidAmount(style.Refraction, 1)
                && ValidAmount(style.BlurSigma) && ValidAmount(style.Highlight, 2))
                return true;
            Log::Error(S("Glass: expected tint opacity and refraction in [0, 1], highlight in [0, 2] and nonnegative blur sigma"));
            return false;
        }

        template <typename T>
        void UpdatePreset(T& current, const T& value)
        {
            if (current == value) return;
            current = value;
            RequestNextFrame(FrameReason::Window);
        }

        WindowMaterialStyle* FindWindowPreset(WindowMaterial material)
        {
            if (material == WindowMaterial::Solid || material >= WindowMaterial::Count)
            {
                Log::Error(S("Window material presets require Subtle, Layered or Frost"));
                return nullptr;
            }
            return &Internal::CurrentPresets().Windows[(u8)material];
        }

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

        constexpr f32 c_minCaptureScale = 0.25f;
        constexpr f32 c_minPrefilterScale = 0.125f;
        enum class BlurMode { Glass, DiffuseGlass, Frost };

        struct BlurPlan
        {
            // Blur passes read only RGB and write opaque pixels, so two alpha bits suffice.
            static constexpr auto c_format = Renderer::ShaderFormat::RGB10A2;

            u32 Passes;
            f32 Spacing;
            f32 Scale;
            f32 FirstRadius = 0.5f;
            bool WideKernel = false;

            f32 Radius(u32 pass) const { return FirstRadius + pass * Spacing; }

            Renderer::ShaderInput Capture() const
            {
                // Limit each reduction to 4:1 so the filter covers thin features.
                f32 scale = fmaxf(Scale, c_minCaptureScale);
                auto source = Renderer::ShaderSource().AtScale(scale).WithFormat(c_format);
                while (scale > Scale)
                {
                    scale = fmaxf(Scale, scale * c_minCaptureScale);
                    source = Downsample(source, scale);
                }
                return source;
            }

            Renderer::Shader Pass(Renderer::Shader shader) const
            {
                return shader.AtScale(Scale).WithFormat(c_format);
            }

            static Renderer::ShaderInput Downsample(Renderer::ShaderInput source, f32 scale)
            {
                return Shaders::LoopUIDownsample({ .source = source }).AtScale(scale).WithFormat(c_format);
            }

            Renderer::ShaderInput Apply(Renderer::ShaderInput input, u32 first, u32 end) const
            {
                for (u32 i = first; i < end; ++i)
                    input = Pass(WideKernel ? Shaders::LoopUIWideBlur({ .source = input })
                                            : Shaders::LoopUIBlur({ .radius = Radius(i), .source = input }));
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
                // Kawase passes at radii 0.5 + i*s give a total variance of a*s^2 + b*s + n/2.
                const f32 b = (f32)n * (n - 1) / 2;
                const f32 a = b * (2 * n - 1) / 3;
                const f32 c = 0.5f * n - variance;
                const f32 maxSpacing = n < 4 ? 0.5f : n < 8 ? 2.0f / 3.0f : 1.0f;
                const bool fits = (a * maxSpacing + b) * maxSpacing + c >= 0;
                if (fits || i + 1 == std::size(passCounts))
                    return { n, (sqrtf(b * b - 4 * a * c) - b) / (2 * a), scale };
            }
        }

        BlurPlan PlanBlur(f32 logicalSigma, BlurMode mode)
        {
            constexpr f32 targetSigma = 1.25f;
            constexpr f32 wideSigma = 1.5f;
            const f32 physicalSigma = logicalSigma * Renderer::GetFrameScale();
            const bool frost = mode == BlurMode::Frost;
            if (frost && physicalSigma < 1)
            {
                // Split subpixel variance between two bilinear filters. At zero just compose the tint.
                return { physicalSigma == 0 ? 1u : 2u, 0, 1, 0.5f * physicalSigma * physicalSigma };
            }
            if (physicalSigma <= targetSigma) return PlanKawase(physicalSigma * physicalSigma, 1);
            const bool wide = mode != BlurMode::Glass && physicalSigma > wideSigma / c_minCaptureScale;
            const f32 minScale = wide ? (frost ? 1.0f / 64 : 1.0f / 16) : c_minCaptureScale;
            const f32 target = wide ? wideSigma : targetSigma;
            const f32 scale = fmaxf(minScale, target / physicalSigma);
            const f32 sigma = fmaxf(target, physicalSigma * minScale);
            // Box filtering and bilinear reconstruction contribute about 1/12 + 1/6
            // texel squared per axis at the reduced resolution.
            const f32 variance = sigma * sigma - 0.25f;
            if (variance > 2) return PlanKawase(variance, scale);
            // Below the glass prefilter threshold the lens still needs the
            // intermediate soft image. Frost only needs the combined result.
            if (wide && (frost || scale >= c_minPrefilterScale)) return { 1, 0, scale, 0, true };

            // Bilinear variance grows linearly between texel centers. Beyond tap
            // distances (0.5, 1), widening both by delta adds (1 + 3) * delta.
            const f32 delta = fmaxf(0, variance - 1.5f) * 0.25f;
            return { 2, fminf(0.5f, variance - 1), scale, 0.5f + delta };
        }

        void BlurGlass(Shaders::LoopUIGlassParams& glass, f32 sigma, bool needsDetail)
        {
            if (sigma == 0) return;
            const auto mode = needsDetail && glass.diffusion >= 0.3f ? BlurMode::DiffuseGlass : BlurMode::Glass;
            const auto plan = PlanBlur(sigma, mode);
            if (plan.Scale < c_minPrefilterScale) glass.sharp = glass.sharp.AtScale(0.5f);
            auto source = needsDetail ? glass.sharp : plan.Capture();
            if (needsDetail && plan.Scale < 1) source = BlurPlan::Downsample(source, plan.Scale);
            const u32 split = glass.travel == 0 ? plan.Passes : plan.Passes / 2;
            glass.soft = plan.Apply(source, 0, split);
            glass.diffuse = plan.Apply(glass.soft, split, plan.Passes);
            if (!needsDetail) glass.sharp = glass.soft;
        }

        using GlyphContrast = Renderer::Internal::GlyphContrast;

        f32 ClearInkThreshold(const Shaders::LoopUIGlassParams& glass)
        {
            // Invert clearTint at the ink cutoff, using the luma weights from contrast.wgsl.
            const auto& tint = glass.tint;
            const f32 luma = 0.3f * tint[0] + 0.59f * tint[1] + 0.11f * tint[2];
            const f32 transmitted = glass.clearGain * (1 - tint[3]);
            return max(0.0f, 0.46f - tint[3] * luma) / max(1e-6f, transmitted);
        }

        void SetGlassContrast(GlyphContrast& contrast, Renderer::ShaderInput source, f32 threshold)
        {
            contrast.Threshold = threshold;
            if (contrast.Advance)
            {
                source = Shaders::LoopUIGlassInk({
                    .threshold = threshold, .advance = *contrast.Advance,
                    .source = source, .previous = source,
                }).WithFormat(Renderer::ShaderFormat::RGBA16Float);
            }
            contrast.Source = source;
        }

        Renderer::Shader BuildGlass(const GlassStyle& style, SurfaceTint tint, f32 textContrast,
            f32 thickness, GlyphContrast* contrast)
        {
            const f32 compact = (1 - thickness) * (1 - thickness);
            const auto sharp = Renderer::ShaderSource();
            Shaders::LoopUIGlassParams glass = {
                .highlight = style.Highlight,
                .blurSigma = style.BlurSigma,
                .tint = { tint.R, tint.G, tint.B, tint.A },
                .sharp = sharp, .soft = sharp, .diffuse = sharp,
            };
            const f32 transmission = 1 - tint.A;
            const f32 transmissionSquared = transmission * transmission;
            const bool adaptive = contrast && thickness == 0;
            f32 interiorSigma = style.BlurSigma;
            if (style.Optics == GlassOptics::Clear)
            {
                const bool dark = Settings::IsEffectiveThemeDark();
                const bool themeTint = !style.TintColor;
                glass.tint[3] += compact * (transmission - transmissionSquared * transmissionSquared);
                glass.clearGain = dark && themeTint ? 1.0f : 1 + tint.A * (1.5f - 0.6f * compact);
                glass.travel = style.Refraction;
                const f32 ambient = dark ? 0.0f : 1.0f;
                glass.ambient = ambient + (0.2f - ambient) * compact;
                if (style.Refraction > 0) interiorSigma *= 1 + compact;
                BlurGlass(glass, interiorSigma, false);
                if (adaptive && (themeTint || (tint.R == 1 && tint.G == 1 && tint.B == 1)))
                    SetGlassContrast(*contrast, glass.diffuse, ClearInkThreshold(glass));
            }
            else
            {
                constexpr f32 maxTravel = 1.607214f;
                glass.travel = maxTravel * style.Refraction;
                if (style.Refraction > 0) interiorSigma += thickness * fminf(8, 2 * style.BlurSigma);
                if (textContrast != 0)
                {
                    const f32 neutral = 1 - (max(tint.R, max(tint.G, tint.B)) - min(tint.R, min(tint.G, tint.B)));
                    glass.diffusion = neutral * (1 - transmissionSquared);
                    if (textContrast > 0) glass.diffusion += 0.2f * glass.diffusion * (1 - glass.diffusion);
                    glass.travel *= 1 - glass.diffusion * (1 - thickness);
                    glass.ambient = max(textContrast, 0.0f) * 0.29f * compact;
                }
                BlurGlass(glass, interiorSigma, glass.travel > 0);
                if (adaptive && textContrast < 0 && glass.diffusion > 0.3f)
                {
                    glass.darkTint = Theme::GetBuiltInDark().Colors[(u8)Theme::ColorToken::SurfaceRaised].Luminance() / 255.0f;
                    SetGlassContrast(*contrast, glass.diffuse, 0.22f);
                    glass.darkThreshold = contrast->SampleThreshold();
                }
            }
            glass.ink = contrast ? contrast->Source.Or(glass.diffuse) : glass.diffuse;
            return Shaders::LoopUIGlass(glass);
        }
    }

    f32 Internal::GlassThickness(f32 width, f32 height)
    {
        constexpr f32 start = 64, end = 192;
        const f32 t = fminf(1, fmaxf(0, (fminf(width, height) - start) / (end - start)));
        return t * t * (3 - 2 * t);
    }

    Internal::SurfacePresets* Internal::FindSurfacePresets(MaterialVariant variant)
    {
        if (variant >= MaterialVariant::Count)
        {
            Log::Error(S("Invalid material variant"));
            return nullptr;
        }
        return &CurrentPresets().Surfaces[(u8)variant];
    }

    WindowMaterialStyle GetWindowPreset(WindowMaterial material)
    {
        const auto* preset = FindWindowPreset(material);
        return preset ? *preset : WindowMaterialStyle{};
    }

    bool SetWindowPreset(WindowMaterial material, const WindowMaterialStyle& style)
    {
        auto* preset = FindWindowPreset(material);
        if (!preset) return false;
        if (!ValidOpacity(style.TintOpacity))
        {
            Log::Error(S("Window material: expected tint opacity in [0, 1]"));
            return false;
        }
        UpdatePreset(*preset, style);
        return true;
    }

    FrostStyle GetFrostPreset(MaterialVariant variant)
    {
        const auto* presets = Internal::FindSurfacePresets(variant);
        return presets ? presets->Frost : FrostStyle{};
    }

    GlassStyle GetGlassPreset(MaterialVariant variant)
    {
        const auto* presets = Internal::FindSurfacePresets(variant);
        return presets ? presets->Glass : GlassStyle{};
    }

    bool SetFrostPreset(MaterialVariant variant, const FrostStyle& style)
    {
        auto* presets = Internal::FindSurfacePresets(variant);
        if (!presets || !ValidateStyle(style)) return false;
        UpdatePreset(presets->Frost, style);
        return true;
    }

    bool SetGlassPreset(MaterialVariant variant, const GlassStyle& style)
    {
        auto* presets = Internal::FindSurfacePresets(variant);
        if (!presets || !ValidateStyle(style)) return false;
        UpdatePreset(presets->Glass, style);
        return true;
    }

    bool ResetSurfacePreset(SurfaceMaterial material, MaterialVariant variant)
    {
        auto* presets = Internal::FindSurfacePresets(variant);
        if (!presets) return false;
        const auto& original = c_defaults.Surfaces[(u8)variant];
        if (material == SurfaceMaterial::Frost) UpdatePreset(presets->Frost, original.Frost);
        else if (material == SurfaceMaterial::Glass) UpdatePreset(presets->Glass, original.Glass);
        else
        {
            Log::Error(S("Surface presets require Frost or Glass"));
            return false;
        }
        return true;
    }

    void ResetPresets() { UpdatePreset(Internal::CurrentPresets(), c_defaults); }

    Renderer::Shader Frost(const FrostStyle& style)
    {
        if (!ValidateStyle(style)) return {};
        const SurfaceTint tint(ResolveTint(style.TintColor), style.ResolvedTintOpacity());
        if (tint.A >= 1) return tint.Solid();

        const auto plan = PlanBlur(style.BlurSigma, BlurMode::Frost);
        const u32 finalPass = plan.Passes - 1;
        const auto composed = plan.Pass(Shaders::LoopUIFrost({
            .tint = { tint.R, tint.G, tint.B, tint.A },
            .opacity = style.ResolvedLuminosityOpacity(),
            .saturation = style.SaturationBoost,
            .radius = plan.Radius(finalPass),
            .wide = plan.WideKernel,
            .source = plan.Apply(plan.Capture(), 0, finalPass),
        }));
        if (style.NoiseStrength == 0) return composed;
        return Shaders::LoopUIGrain({ .strength = style.NoiseStrength, .source = composed });
    }

    Renderer::Shader Glass(const GlassStyle& style)
    {
        if (!ValidateStyle(style)) return {};
        const Color color = ResolveTint(style.TintColor);
        const SurfaceTint tint(color, style.TintOpacity);
        if (tint.A >= 1) return tint.Solid();

        const f32 textContrast = style.Optics == GlassOptics::Clear || style.TintColor || tint.A == 0 ? 0 :
            (Theme::GetColor(Theme::ColorToken::Text).Luminance() - color.Luminance()) / 255.0f;
        return Renderer::Internal::MakeSizedShader([style, tint, textContrast](f32 width, f32 height, GlyphContrast* contrast) {
            return BuildGlass(style, tint, textContrast, Internal::GlassThickness(width, height), contrast);
        });
    }
}

namespace UI
{
    f32 WindowMaterialStyle::ResolvedTintOpacity(WindowMaterial material) const
    {
        if (TintOpacity) return *TintOpacity;
        if (S_PLATFORM_MACOS && material == WindowMaterial::Subtle) return Settings::IsEffectiveThemeDark() ? 0.50f : 0.60f;
        if (S_PLATFORM_MACOS && material == WindowMaterial::Layered) return Settings::IsEffectiveThemeDark() ? 0.25f : 0.30f;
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
