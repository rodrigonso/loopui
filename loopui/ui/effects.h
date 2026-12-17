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

        f32 ResolvedTintOpacity() const;
        f32 ResolvedLuminosityOpacity() const;
        constexpr bool operator==(const FrostStyle&) const = default;
    };

    struct LiquidGlassStyle
    {
        Opt<Color> TintColor = {};
        Opt<f32> TintOpacity = {};
        f32 Refraction = 24.0f;
        f32 BlurRadius = 10.0f;
        f32 Highlight = 0.04f;

        f32 ResolvedTintOpacity() const;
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
