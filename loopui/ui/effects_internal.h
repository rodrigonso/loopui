#pragma once
#include "loopui/ui/effects.h"

namespace UI::Effects::Internal
{
    f32 GlassThickness(f32 width, f32 height);
    bool ValidatePreset(const WindowBackdropStyle& style);
    bool ValidatePreset(const FrostStyle& style);
    bool ValidatePreset(const LiquidGlassStyle& style);
}
