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

    // How long things take to move, in milliseconds. Every animation names one of these, so the
    // toolkit moves at a few shared speeds, kept short so a desktop UI keeps up with the hand that
    // drives it. Under reduced motion each resolves to zero.
    namespace Motion
    {
        inline constexpr f32 Hover = 100.0f;  // a reveal that follows the pointer
        inline constexpr f32 State = 120.0f;  // a control changing value: checked, toggled, reordered
        inline constexpr f32 Enter = 120.0f;  // a popup, flyout or page arriving
        inline constexpr f32 Dialog = 140.0f; // a modal arriving
        inline constexpr f32 Exit = 100.0f;   // anything leaving
        inline constexpr f32 Expand = 120.0f; // content growing, shrinking or crossfading, themes included

        // The scale a floating layer grows from as it enters, and shrinks to as it leaves.
        inline constexpr f32 EnterScale = 0.96f;

        // The duration to animate over: durationMs, or zero while motion is reduced.
        f32 Duration(f32 durationMs);
    }

    // Under reduced motion every animation lands on its target at once.
    f32 Animate(AnimFloat* a, f32 target, f32 durationMs, Easing easing = Easing::EaseOut);
    void AnimateFrom(AnimFloat* a, f32 from, f32 target, f32 durationMs, Easing easing = Easing::EaseOut);
    Color Animate(AnimColor* a, Color target, f32 durationMs, Easing easing = Easing::EaseOut);

    // Advance the animation by the current frame's delta. Unlike Animate() this never
    // retargets, so it is what a component calls every frame to tick an animation some
    // other code path started. It ticks at most once per frame and, like Animate(), skips
    // the frame the animation was started on, so one AnimFloat can safely be driven by both.
    f32 Advance(AnimFloat* a);

    // Instantly set value and target, cancelling any in-progress animation.
    void Snap(AnimFloat* a, f32 value);
}
