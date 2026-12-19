#pragma once

#include "loopui/platform/renderer/types.h"
#include "loopui/ui/frame.h"

namespace UI
{
    struct WindowBackdropStyle
    {
        Opt<Color> TintColor = {};
        Opt<f32> TintOpacity = {};
        Opt<Color> FallbackColor = {};

        f32 ResolvedTintOpacity(WindowBackdrop backdrop) const;
        constexpr bool operator==(const WindowBackdropStyle&) const = default;
    };

    struct FrostStyle
    {
        Opt<Color> TintColor = {};
        Opt<f32> TintOpacity = {};
        Opt<f32> LuminosityOpacity = {};
        f32 BlurSigma = 30.0f;
        f32 SaturationBoost = 1.0f;
        f32 NoiseStrength = 0.02f;

        static constexpr FrostStyle Light()
        {
            return { .LuminosityOpacity = 0.60f, .BlurSigma = 12.0f, .NoiseStrength = 0.01f };
        }

        static constexpr FrostStyle Regular() { return {}; }

        static constexpr FrostStyle Heavy()
        {
            return { .LuminosityOpacity = 0.92f, .BlurSigma = 48.0f, .NoiseStrength = 0.03f };
        }

        f32 ResolvedTintOpacity() const;
        f32 ResolvedLuminosityOpacity() const;
        constexpr bool operator==(const FrostStyle&) const = default;
    };

    enum class LiquidGlassVariant : u8 { Regular, Clear };

    struct LiquidGlassStyle
    {
        Opt<Color> TintColor = {};
        f32 TintOpacity = 0.32f;
        f32 Refraction = 0.60f;
        f32 BlurSigma = 4.0f;
        f32 Highlight = 0.40f;
        LiquidGlassVariant Variant = LiquidGlassVariant::Regular;

        static constexpr LiquidGlassStyle Clear()
        {
            return { .TintColor = Color(0xffffff), .TintOpacity = 0.08f, .Refraction = 0.90f,
                .BlurSigma = 1.5f, .Highlight = 0.55f, .Variant = LiquidGlassVariant::Clear };
        }

        constexpr bool operator==(const LiquidGlassStyle&) const = default;
    };

    namespace Effects
    {
        // Colors use RGB. Omit opacity for the platform default, or set zero for no tint.
        WindowBackdropStyle GetWindowBackdropPreset(WindowBackdrop backdrop);
        bool SetWindowBackdropPreset(WindowBackdrop backdrop, const WindowBackdropStyle& style);

        FrostStyle GetFrostPreset();
        LiquidGlassStyle GetLiquidGlassPreset();
        bool SetFrostPreset(const FrostStyle& style);
        bool SetLiquidGlassPreset(const LiquidGlassStyle& style);

        Renderer::Shader Frost(const FrostStyle& style = {});
        Renderer::Shader LiquidGlass(const LiquidGlassStyle& style = {});
    }
}
