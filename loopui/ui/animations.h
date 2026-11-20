#pragma once
#include "loopui/core/types/basictypes.h"

namespace UI
{
    enum class Easing : u8
    {
        Linear = 0,
        EaseIn,
        EaseOut,
        EaseInOut,
    };

    struct AnimFloat
    {
        f32 Value = 0.0f;
        f32 From = 0.0f;
        f32 Target = 0.0f;
        f32 Duration = 0.0f;
        f32 Elapsed = 0.0f;
        u32 LastUpdatedFrame = 0;
        Easing Easing = Easing::EaseOut;
        u8 Finished : 1 = true;
        u8 Initialized : 1 = false;
    };

    struct AnimColor
    {
        Color Value = {};
        Color From = {};
        Color Target = {};
        f32 Duration = 0.0f;
        f32 Elapsed = 0.0f;
        u32 LastUpdatedFrame = 0;
        Easing Easing = Easing::EaseOut;
        u8 Finished : 1 = true;
        u8 Initialized : 1 = false;
    };

    namespace Motion
    {
        inline constexpr f32 Hover = 100.0f;
        inline constexpr f32 State = 120.0f;
        inline constexpr f32 Enter = 120.0f;
        inline constexpr f32 Dialog = 140.0f;
        inline constexpr f32 Exit = 100.0f;
        inline constexpr f32 Expand = 120.0f;

        inline constexpr f32 EnterScale = 0.96f;

        f32 Duration(f32 durationMs);
    }

    f32 Animate(AnimFloat* a, f32 target, f32 durationMs, Easing easing = Easing::EaseOut);
    void AnimateFrom(AnimFloat* a, f32 from, f32 target, f32 durationMs, Easing easing = Easing::EaseOut);
    Color Animate(AnimColor* a, Color target, f32 durationMs, Easing easing = Easing::EaseOut);

    f32 Advance(AnimFloat* a);

    void Snap(AnimFloat* a, f32 value);
}
