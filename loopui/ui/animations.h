#pragma once
#include "loopui/core/types/basictypes.h"

namespace UI::Motion
{
    inline constexpr f32 GlassContrast = 80.0f;
    inline constexpr f32 Hover = 100.0f;
    inline constexpr f32 Fade = 100.0f;
    inline constexpr f32 State = 120.0f;
    inline constexpr f32 Enter = 120.0f;
    inline constexpr f32 Dialog = 140.0f;
    inline constexpr f32 Exit = 100.0f;
    inline constexpr f32 Expand = 120.0f;

    inline constexpr f32 EnterScale = 0.96f;
}

namespace UI::Animation
{
    enum class Easing : u8
    {
        Linear = 0,
        EaseIn,
        EaseOut,
        EaseInOut,
        SmoothStep,
    };

    enum class Kind : u8 { Transition, Decorative };

    template <typename T> struct State
    {
        T Value = {};
        T From = {};
        T Target = {};
        u64 StartUs = 0;
        f32 Duration = 0.0f;
        Animation::Easing Easing = Animation::Easing::EaseOut;
        Animation::Kind Kind = Animation::Kind::Transition;
        u8 Finished : 1 = true;
        u8 Initialized : 1 = false;
    };

    using Float = State<f32>;
    using Color = State<::Color>;

    f32 Duration(f32 durationMs);
    f32 Progress(u64 startUs, f32 durationMs, Kind kind = Kind::Transition);
    f32 Phase(f32 periodMs, f32 heldPhase = 0.0f);
    bool Approach(f32& value, f32 target, f32 rate, f32 epsilon = 0.01f);

    f32 To(Float* a, f32 target, f32 durationMs, Easing easing = Easing::EaseOut);
    ::Color To(Color* a, ::Color target, f32 durationMs, Easing easing = Easing::EaseOut);
    void From(Float* a, f32 from, f32 target, f32 durationMs, Easing easing = Easing::EaseOut);
    void Snap(Float* a, f32 value);
}
