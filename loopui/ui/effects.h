#pragma once

#include "loopui/platform/renderer/types.h"

namespace UI
{
    struct FrostStyle
    {
        Color TintColor = {};
        f32 TintOpacity = 0.5f;
        Opt<f32> LuminosityOpacity = {};
        f32 BlurSigma = 30.0f;
        f32 SaturationBoost = 1.0f;
        f32 NoiseStrength = 0.02f;
    };

    struct LiquidGlassStyle
    {
        f32 Refraction = 26.0f;
        f32 BlurRadius = 4.0f;
        f32 Highlight = 1.0f;
        Color Tint = {};
    };

    namespace Effects
    {
        Renderer::Shader Frost();
        Renderer::Shader Frost(const FrostStyle& style);
        Renderer::Shader LiquidGlass(const LiquidGlassStyle& style = {});
    }
}
