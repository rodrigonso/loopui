#pragma once
#include "loopui/ui/theme.h"

struct SArena;

namespace UI::Theme::Internal
{
    struct Preferences
    {
        Id Selected = System;
        Accent Accent = DefaultAccent;
        Opt<Color> CustomAccent;
        Font::Family FontFamily;
        u32 FontSize = 0;
        bool UseRoundedCorners = true;
        u32 RoundnessPercent = 100;
    };

    struct State;
    State* Create(SArena* permanentArena, const Preferences* preferences);
    void Bind(State* theme);
    void CompleteInitialization();
    void BeginFrame();
    void EndFrame();
    void Apply(bool animate = true);
    const Definition* Find(Id id);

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
    f32 Roundness();
    ForegroundEdge ResolveForegroundEdge(Color fill, Color border, bool needHoverBorder);
    StateOverlays ResolveStateOverlays(Color fill);
}
