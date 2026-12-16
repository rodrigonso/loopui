#include "loopui/pch.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/frame_internal.h"

namespace UI::Animation
{
    namespace
    {
        f32 ApplyEasing(f32 t, Easing easing)
        {
            switch (easing)
            {
            case Easing::Linear: return t;
            case Easing::EaseIn: return t * t;
            case Easing::EaseOut: return t * (2.0f - t);
            case Easing::EaseInOut: return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
            case Easing::SmoothStep: return t * t * (3.0f - 2.0f * t);
            }
            return t;
        }

        f32 Mix(f32 from, f32 to, f32 t) { return from + (to - from) * t; }

        ::Color Mix(::Color from, ::Color to, f32 t) { return ::Color::Lerp(from, to, t); }

        void RequestAnimation(Kind kind)
        {
            RequestNextFrame(kind == Kind::Decorative ? FrameReason::Decorative : FrameReason::Animation);
        }

        f32 Fraction(u64 nowUs, u64 startUs, f32 durationMs)
        {
            if (nowUs <= startUs) return 0.0f;
            const f32 elapsedMs = (f32)(nowUs - startUs) / 1000.0f;
            return elapsedMs >= durationMs ? 1.0f : elapsedMs / durationMs;
        }

        template <typename T> T SnapTo(State<T>* a, T value)
        {
            a->Value = a->From = a->Target = value;
            a->Duration = 0.0f;
            a->Initialized = a->Finished = true;
            return value;
        }

        template <typename T> T AnimateTo(State<T>* a, T target, f32 durationMs, Easing easing)
        {
            if (!a->Initialized) return SnapTo(a, target);
            if (a->Finished && a->Target == target) return a->Value;
            const f32 ms = Duration(durationMs);
            if (ms == 0.0f) return SnapTo(a, target);

            const u64 now = GetFrameTimeUs();
            if (!a->Finished)
            {
                const f32 t = Fraction(now, a->StartUs, a->Duration);
                a->Finished = t == 1.0f;
                a->Value = a->Finished ? a->Target : Mix(a->From, a->Target, ApplyEasing(t, a->Easing));
            }
            if (target != a->Target)
            {
                a->From = a->Value;
                a->Target = target;
                a->StartUs = now;
                a->Duration = ms;
                a->Easing = easing;
                a->Finished = a->Value == target;
            }
            if (!a->Finished) RequestAnimation(a->Kind);
            return a->Value;
        }
    }

    f32 Duration(f32 durationMs)
    {
        return durationMs > 0.0f && isfinite(durationMs) && !Internal::IsMotionReduced() ? durationMs : 0.0f;
    }

    f32 Progress(u64 startUs, f32 durationMs, Kind kind)
    {
        const f32 ms = Duration(durationMs);
        if (ms == 0.0f) return 1.0f;
        const f32 t = Fraction(GetFrameTimeUs(), startUs, ms);
        if (t < 1.0f) RequestAnimation(kind);
        return t;
    }

    f32 Phase(f32 periodMs, f32 heldPhase)
    {
        const f64 us = (f64)periodMs * 1000.0;
        S_FAIL_IF(!(us >= 1.0 && us < (f64)UINT64_MAX), S("Animation period must be at least one microsecond and fit in u64"));
        if (Internal::IsMotionReduced()) return heldPhase;
        RequestAnimation(Kind::Decorative);
        const u64 periodUs = (u64)us;
        return (f32)(GetFrameTimeUs() % periodUs) / (f32)periodUs;
    }

    bool Approach(f32& value, f32 target, f32 rate, f32 epsilon)
    {
        if (value == target) return false;
        const f32 next = rate > 0.0f ? value + (target - value) * rate : value;
        const f32 remaining = target - next;
        const bool stalled = rate > 0.0f && next == value;
        value = rate >= 1.0f || stalled || (remaining > -epsilon && remaining < epsilon) ? target : next;
        return value != target;
    }

    f32 To(Float* a, f32 target, f32 durationMs, Easing easing)
    {
        if (!isfinite(target)) return a->Initialized ? a->Value : 0.0f;
        return AnimateTo(a, target, durationMs, easing);
    }

    ::Color To(Color* a, ::Color target, f32 durationMs, Easing easing) { return AnimateTo(a, target, durationMs, easing); }

    void From(Float* a, f32 from, f32 target, f32 durationMs, Easing easing)
    {
        Snap(a, from);
        To(a, target, durationMs, easing);
    }

    void Snap(Float* a, f32 value) { SnapTo(a, value); }
}
