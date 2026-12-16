#pragma once

#include "loopui/ui/theme.h"

namespace UI
{
    struct LiquidGlassStyle
    {
        f32 Refraction = 26.0f;
        f32 BlurRadius = 4.0f;
        f32 Highlight = 1.0f;
    };

    namespace Effects
    {
        Renderer::Shader Frost(const FrostStyle& style = Theme::FrostMaterial());
        Renderer::Shader LiquidGlass(const LiquidGlassStyle& style = {});
    }
}
