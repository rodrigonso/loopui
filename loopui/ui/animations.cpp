#include "loopui/pch.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/settings.h"
#include "loopui/runtime/runtime.h"

namespace UI
{
    namespace
    {
        f32 ApplyEasing(f32 t, Easing easing)
        {
            switch (easing)
            {
            case Easing::Linear:
                return t;
            case Easing::EaseIn:
                return t * t;
            case Easing::EaseOut:
                return t * (2.0f - t);
            case Easing::EaseInOut:
                return t < 0.5f ? 2.0f * t * t : 1.0f - (-2.0f * t + 2.0f) * (-2.0f * t + 2.0f) * 0.5f;
            default:
                return t;
            }
        }

        f32 Mix(f32 from, f32 to, f32 t) { return from + (to - from) * t; }

        Color Mix(Color from, Color to, f32 t) { return Color::Lerp(from, to, t); }

        template <typename T> void Place(Anim<T>* a, T value)
        {
            a->Initialized = true;
            a->Value = value;
            a->From = value;
            a->Target = value;
            a->Duration = 0.0f;
            a->Finished = true;
        }

        template <typename T> T Step(Anim<T>* a)
        {
            if (a->Finished) return a->Value;

            const u64 now = Runtime::GetFrameTimeUs();
            const f32 elapsedMs = now > a->StartUs ? (f32)(now - a->StartUs) / 1000.0f : 0.0f;
            if (!(a->Duration > 0.0f) || elapsedMs >= a->Duration)
            {
                a->Value = a->Target;
                a->Finished = true;
                return a->Value;
            }

            a->Value = Mix(a->From, a->Target, ApplyEasing(elapsedMs / a->Duration, a->Easing));
            Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
            return a->Value;
        }

        template <typename T> void Start(Anim<T>* a, T from, T target, f32 durationMs, Easing easing)
        {
            const f32 ms = Motion::Duration(durationMs);
            Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
            if (!(ms > 0.0f) || !isfinite(ms))
            {
                Place(a, target);
                return;
            }

            a->Initialized = true;
            a->Value = from;
            a->From = from;
            a->Target = target;
            a->StartUs = Runtime::GetFrameTimeUs();
            a->Duration = ms;
            a->Easing = easing;
            a->Finished = false;
        }

        template <typename T> T AnimateTo(Anim<T>* a, T target, f32 durationMs, Easing easing)
        {
            if (!a->Initialized)
            {
                Place(a, target);
                return target;
            }

            if (target != a->Target) Start(a, Step(a), target, durationMs, easing);
            return Step(a);
        }
    }

    f32 Motion::Duration(f32 durationMs) { return Settings::IsMotionReduced() ? 0.0f : durationMs; }

    f32 Animate(AnimFloat* a, f32 target, f32 durationMs, Easing easing)
    {
        if (!isfinite(target)) return a->Initialized ? a->Value : 0.0f;
        return AnimateTo(a, target, durationMs, easing);
    }

    Color Animate(AnimColor* a, Color target, f32 durationMs, Easing easing) { return AnimateTo(a, target, durationMs, easing); }

    void AnimateFrom(AnimFloat* a, f32 from, f32 target, f32 durationMs, Easing easing) { Start(a, from, target, durationMs, easing); }

    void Snap(AnimFloat* a, f32 value) { Place(a, value); }
}
