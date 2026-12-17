#pragma once
#include "loopui/ui/effects.h"

namespace UI::Effects::Internal
{
    bool ValidatePreset(const WindowBackdropStyle& style);
    bool ValidatePreset(const FrostStyle& style);
    bool ValidatePreset(const LiquidGlassStyle& style);
}
