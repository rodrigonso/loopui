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
    struct ForegroundEdge
    {
        Color Border;
        Color HoverBorder;
        Color TopHighlight;
        bool InteractiveEdge;
    };

    struct StateOverlays
    {
        Color Hover;
        Color Pressed;
    };

    bool IsAccentApplied();
    bool IsActiveDark();
    ForegroundEdge ResolveForegroundEdge(Color fill, Color border, bool needHoverBorder);
    StateOverlays ResolveStateOverlays(Color fill);
    void UpdateTransitions();
}
