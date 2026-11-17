#include "loopui/pch.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/settings.h"
#include "loopui/runtime/runtime.h"

namespace UI
{
    u32 GetCurrentFrame();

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

        u8 LerpChannel(u8 from, u8 to, f32 t) { return (u8)((f32)from + ((f32)to - (f32)from) * t + 0.5f); }

        Color LerpColor(Color from, Color to, f32 t)
        {
            return { LerpChannel(from.R, to.R, t), LerpChannel(from.G, to.G, t), LerpChannel(from.B, to.B, t),
                LerpChannel(from.A, to.A, t) };
        }
    }

    f32 Motion::Duration(f32 durationMs) { return Settings::IsMotionReduced() ? 0.0f : durationMs; }

    f32 Animate(AnimFloat* a, f32 target, f32 durationMs, Easing easing)
    {
        f32 ms = Motion::Duration(durationMs);
        if (!a->Initialized)
        {
            a->Easing = easing;
            a->Initialized = true;
            a->From = target;
            a->Value = target;
            a->Target = target;
            a->Duration = 0.0f;
            a->Elapsed = 0.0f;
            a->Finished = true;
            a->LastUpdatedFrame = GetCurrentFrame();
            return target;
        }

        // Retarget on change
        u32 frame = GetCurrentFrame();
        if (target != a->Target)
        {
            if (ms <= 0.0f)
            {
                a->From = target;
                a->Value = target;
                a->Target = target;
                a->Elapsed = 0.0f;
                a->Duration = 0.0f;
                a->Finished = true;
            }
            else
            {
                a->From = a->Value;
                a->Target = target;
                a->Duration = ms;
                a->Elapsed = 0.0f;
                a->Easing = easing;
                a->Finished = false;
            }
            // Mark this frame so the advance section below doesn't
            // immediately consume a stale delta on the retarget frame.
            a->LastUpdatedFrame = frame;
            Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        }

        // Advance (once per frame)
        if (!a->Finished && a->LastUpdatedFrame != frame)
        {
            a->LastUpdatedFrame = frame;
            f32 deltaMs = Runtime::GetFrameDeltaMs();
            a->Elapsed += deltaMs;
            if (a->Elapsed >= a->Duration)
            {
                a->Elapsed = a->Duration;
                a->Value = a->Target;
                a->Finished = true;
            }
            else
            {
                f32 t = a->Elapsed / a->Duration;
                f32 easedT = ApplyEasing(t, a->Easing);
                a->Value = a->From + (a->Target - a->From) * easedT;
                Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
            }
        }

        return a->Value;
    }

    void AnimateFrom(AnimFloat* a, f32 from, f32 target, f32 durationMs, Easing easing)
    {
        f32 ms = Motion::Duration(durationMs);

        a->Initialized = true;
        a->From = from;
        a->Value = from;
        a->Target = target;
        a->Elapsed = 0.0f;
        a->Easing = easing;
        a->LastUpdatedFrame = GetCurrentFrame();

        if (ms <= 0.0f)
        {
            a->Value = target;
            a->Duration = 0.0f;
            a->Finished = true;
        }
        else
        {
            a->Duration = ms;
            a->Finished = false;
        }

        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
    }

    Color Animate(AnimColor* a, Color target, f32 durationMs, Easing easing)
    {
        f32 ms = Motion::Duration(durationMs);
        if (!a->Initialized)
        {
            a->Easing = easing;
            a->Initialized = true;
            a->From = target;
            a->Value = target;
            a->Target = target;
            a->Duration = 0.0f;
            a->Elapsed = 0.0f;
            a->Finished = true;
            a->LastUpdatedFrame = GetCurrentFrame();
            return target;
        }

        // Retarget on change
        u32 frame = GetCurrentFrame();
        if (target.R != a->Target.R || target.G != a->Target.G || target.B != a->Target.B || target.A != a->Target.A)
        {
            if (ms <= 0.0f)
            {
                a->From = target;
                a->Value = target;
                a->Target = target;
                a->Elapsed = 0.0f;
                a->Duration = 0.0f;
                a->Finished = true;
            }
            else
            {
                a->From = a->Value;
                a->Target = target;
                a->Duration = ms;
                a->Elapsed = 0.0f;
                a->Easing = easing;
                a->Finished = false;
            }
            a->LastUpdatedFrame = frame;
            Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        }

        // Advance (once per frame)
        if (!a->Finished && a->LastUpdatedFrame != frame)
        {
            a->LastUpdatedFrame = frame;
            f32 deltaMs = Runtime::GetFrameDeltaMs();
            a->Elapsed += deltaMs;
            if (a->Elapsed >= a->Duration)
            {
                a->Elapsed = a->Duration;
                a->Value = a->Target;
                a->Finished = true;
            }
            else
            {
                f32 t = a->Elapsed / a->Duration;
                f32 easedT = ApplyEasing(t, a->Easing);
                a->Value = LerpColor(a->From, a->Target, easedT);
                Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
            }
        }

        return a->Value;
    }

    f32 Advance(AnimFloat* a)
    {
        if (a->Finished) return a->Value;

        // Claim the frame the way Animate() does. A component that drives one AnimFloat with both,
        // as every scrolling collection does by retargeting from an event and ticking from the
        // build, would otherwise land here on the retarget frame and swallow the delta Animate()
        // had just stepped over. That delta measures the gap since the last rendered frame, which
        // under demand-driven rendering is however long the UI sat idle, so the first visible frame
        // would start deep into the curve. Claiming the frame also keeps a second call in one frame
        // from ticking twice.
        u32 frame = GetCurrentFrame();
        if (a->LastUpdatedFrame == frame) return a->Value;
        a->LastUpdatedFrame = frame;

        f32 deltaMs = Runtime::GetFrameDeltaMs();
        if (deltaMs <= 0.0f) return a->Value;

        a->Elapsed += deltaMs;
        if (a->Elapsed >= a->Duration)
        {
            a->Elapsed = a->Duration;
            a->Value = a->Target;
            a->Finished = true;
        }
        else
        {
            f32 t = a->Elapsed / a->Duration;
            f32 easedT = ApplyEasing(t, a->Easing);
            a->Value = a->From + (a->Target - a->From) * easedT;
            Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        }
        return a->Value;
    }

    void Snap(AnimFloat* a, f32 value)
    {
        a->Initialized = true;
        a->Value = value;
        a->From = value;
        a->Target = value;
        a->Elapsed = 0.0f;
        a->Duration = 0.0f;
        a->Finished = true;
    }
}
