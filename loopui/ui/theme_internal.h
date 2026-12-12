#pragma once
#include "loopui/ui/theme.h"

namespace UI::Theme::Internal
{
    struct State;
    State* Create(SArena* permanentArena, const AppCatalog& appThemes);
    void Bind(State* theme);

    // UI::Settings owns these selections and persists them; apps change them through it.
    // SetAccent only records the accent: the next SetRegistered applies it.
    void SetAccent(Accent accent, Opt<Color> custom);
    // Like SetAccent: an empty family or a size of 0 keeps the theme's own.
    void SetTypography(const SChar* fontFamily, u32 fontSize);
    void SetRoundedCorners(bool enabled);
    bool SetRegistered(const SChar* id);
    struct ForegroundChrome
    {
        Color Border;
        Color HoverBorder;
        Color TopHighlight;
        Color HoverOverlay;
        Color PressedOverlay;
        bool InteractiveEdge;
    };

    bool IsAccentApplied();
    bool IsActiveDark();
    ForegroundChrome ResolveForegroundChrome(Color fill, Color border);
    void UpdateTransitions();
}
