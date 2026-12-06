#include "loopui/pch.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/settings.h"
#include <cmath>

namespace UI::Internal
{
    namespace
    {
        using ::Input::GesturePhase;

        struct Vec2f { f32 X = 0.0f, Y = 0.0f; };
        struct TouchContact { u32 Id = 0; Point32 Position = {}; };
        struct TouchSample { Point32 Position = {}; u64 TimeUs = 0; };

        enum class TouchMode : u8
        {
            Idle = 0, Pending, Scrolling, DirectDrag,
            TwoPending, TwoPinch, TwoPan, TwoSimultaneous, AfterMulti,
        };

        constexpr u32 c_maxContacts = 8, c_maxHistory = 16;
        constexpr f32 c_scrollSlop = 8.0f, c_minPinchDist = 12.0f;
        constexpr f32 c_pinchLockThreshold = 14.0f, c_panLockThreshold = 12.0f;
        constexpr f32 c_momentumMinSpeed = 100.0f, c_momentumMaxSpeed = 6000.0f;
        constexpr f32 c_momentumStopSpeed = 15.0f, c_momentumFriction = 1.85f;
        constexpr u64 c_velocityWindowUs = 55'000, c_velocityStaleUs = 80'000, c_carryWindowUs = 300'000;

        bool IsTwoFingerMode(TouchMode m)
        {
            return m == TouchMode::TwoPending || m == TouchMode::TwoPinch || m == TouchMode::TwoPan || m == TouchMode::TwoSimultaneous;
        }

        void Emit(Event* before, ::Input::Event src, Point32 pos, u16 mods, u64 nowUs)
        {
            Event e = {};
            static_cast<::Input::Event&>(e) = src;
            e.Position = pos;
            e.Modifiers = mods;
            e.TimestampUs = nowUs;
            InsertLogicalEventBefore(before, e);
        }

        void EmitMove(Event* before, Point32 pos, u16 mods, u64 nowUs) { Emit(before, { .Kind = EventKind::MouseMove }, pos, mods, nowUs); }

        void EmitButton(Event* before, EventKind kind, Point32 pos, u16 mods, u64 nowUs)
        {
            Emit(before, { .Kind = kind, .PointerButton = ::Input::PointerButton::Left }, pos, mods, nowUs);
        }

        void EmitScroll(Event* before, Point32 pos, f32 dx, f32 dy, GesturePhase phase, u16 mods, u64 nowUs)
        {
            Emit(before, { .Kind = EventKind::Scroll, .ScrollDeltaX = dx, .ScrollDeltaY = dy, .ScrollUnit = ::Input::ScrollUnit::Pixel, .GesturePhase = phase }, pos, mods, nowUs);
        }

        void EmitMagnify(Event* before, Point32 pos, f32 delta, GesturePhase phase, u16 mods, u64 nowUs)
        {
            Emit(before, { .Kind = EventKind::Magnify, .GesturePhase = phase, .MagnifyDelta = delta }, pos, mods, nowUs);
        }

        void CancelDirectDrag()
        {
            PointerState& input = g_Context->Input;
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++) { input.ActiveID[k] = 0; input.Mouse[k] = {}; }
            if (input.Drag.SourceID.IsValid()) CancelDrag(input.Drag.SourceID);
        }
    }

    struct TouchState
    {
        TouchContact Contacts[c_maxContacts] = {};
        u32 ContactCount = 0;
        TouchMode Mode = TouchMode::Idle;
        Point32 StartPos = {}, LastPos = {};
        bool SentScroll = false, SentMagnify = false;

        f32 TwoStartDist = 0.0f, TwoLastDist = 0.0f;
        Vec2f TwoStartMid = {}, TwoLastMid = {};

        TouchSample History[c_maxHistory] = {};
        u32 HistoryHead = 0, HistoryCount = 0;

        Vec2f Vel = {}, CarryVel = {};
        u64 CarryUntilUs = 0, MomentumLastUs = 0;
        bool MomentumActive = false;
        Point32 MomentumPos = {};
        u16 MomentumModifiers = 0;

        void TwoFingerMetrics(Vec2f& mid, f32& dist) const
        {
            const Point32 a = Contacts[0].Position, b = Contacts[1].Position;
            dist = hypotf((f32)(b.X - a.X), (f32)(b.Y - a.Y));
            mid = { 0.5f * (f32)(a.X + b.X), 0.5f * (f32)(a.Y + b.Y) };
        }

        void StopMomentum(Event* before, u64 nowUs)
        {
            if (!MomentumActive) return;
            MomentumActive = false;
            Vel = {};
            EmitScroll(before, MomentumPos, 0.0f, 0.0f, GesturePhase::Ended, MomentumModifiers, nowUs);
        }

        void RecordHistory(Point32 pos, u64 nowUs)
        {
            if (HistoryCount > 0)
            {
                const u32 last = (HistoryHead + c_maxHistory - 1) % c_maxHistory;
                if (History[last].TimeUs == nowUs) { History[last].Position = pos; return; }
            }
            History[HistoryHead] = { pos, nowUs };
            HistoryHead = (HistoryHead + 1) % c_maxHistory;
            if (HistoryCount < c_maxHistory) HistoryCount++;
        }

        bool ComputeLaunchVelocity(u64 nowUs, Vec2f& out) const
        {
            out = {};
            if (HistoryCount < 2) return false;
            auto sample = [&](u32 back) -> const TouchSample& { return History[(HistoryHead + c_maxHistory - 1 - back) % c_maxHistory]; };
            const TouchSample& newest = sample(0);
            if (nowUs < newest.TimeUs || (nowUs - newest.TimeUs) > c_velocityStaleUs) return false;

            // 1:1 release velocity over 55ms, skipping trailing lift-off stalls (< 80 px/s in final 25ms).
            f32 sumDx = 0.0f, sumDy = 0.0f, sumDt = 0.0f;
            for (u32 back = 0; back + 1 < HistoryCount; back++)
            {
                const TouchSample &b = sample(back), &a = sample(back + 1);
                if (newest.TimeUs < a.TimeUs || (newest.TimeUs - a.TimeUs) > c_velocityWindowUs) break;
                if (b.TimeUs <= a.TimeUs) continue;
                const f32 dt = max(0.008f, (f32)(b.TimeUs - a.TimeUs) * 1e-6f);
                const f32 dx = (f32)(a.Position.X - b.Position.X), dy = (f32)(a.Position.Y - b.Position.Y);
                if (sumDt == 0.0f && (newest.TimeUs - a.TimeUs) <= 25'000 && hypotf(dx, dy) / dt < 80.0f && back + 2 < HistoryCount) continue;
                if (sumDt > 0.0f && (dx * sumDx + dy * sumDy) < 0.0f) break;
                sumDx += dx; sumDy += dy; sumDt += dt;
            }
            if (sumDt <= 0.0f) return false;

            out = { sumDx / sumDt, sumDy / sumDt };
            f32 speed = hypotf(out.X, out.Y);
            if (speed < c_momentumMinSpeed) return false;
            if (nowUs <= CarryUntilUs && (CarryVel.X * out.X + CarryVel.Y * out.Y) > 0.0f)
            {
                out = { out.X + CarryVel.X * 0.5f, out.Y + CarryVel.Y * 0.5f };
                speed = hypotf(out.X, out.Y);
            }
            if (speed > c_momentumMaxSpeed) { const f32 s = c_momentumMaxSpeed / speed; out = { out.X * s, out.Y * s }; }
            return true;
        }

        void OnDown(Event* evt, u32 idx, u64 nowUs)
        {
            const Point32 pos = evt->Position;
            const u16 mods = evt->Modifiers;
            CarryVel = MomentumActive ? Vel : Vec2f{};
            CarryUntilUs = MomentumActive ? nowUs + c_carryWindowUs : 0;
            StopMomentum(evt, nowUs);

            if (idx == ContactCount && ContactCount < c_maxContacts) Contacts[ContactCount++] = { evt->TouchId, pos };
            else if (idx < ContactCount) Contacts[idx].Position = pos;

            if (ContactCount == 1)
            {
                StartPos = LastPos = pos;
                SentScroll = SentMagnify = false;
                Vel = {};
                HistoryHead = HistoryCount = 0;
                RecordHistory(pos, nowUs);

                const PointerTargets targets = FindPointerTargets(pos);
                if (targets.TouchActionNone || !targets.Scroll)
                {
                    Mode = TouchMode::DirectDrag;
                    EmitMove(evt, pos, mods, nowUs);
                    EmitButton(evt, EventKind::PointerDown, pos, mods, nowUs);
                }
                else Mode = TouchMode::Pending;
            }
            else if (ContactCount == 2)
            {
                if (Mode == TouchMode::DirectDrag) CancelDirectDrag();
                else if (Mode == TouchMode::Scrolling && SentScroll) EmitScroll(evt, LastPos, 0.0f, 0.0f, GesturePhase::Ended, mods, nowUs);
                SentScroll = SentMagnify = false;
                TwoFingerMetrics(TwoStartMid, TwoStartDist);
                TwoLastMid = TwoStartMid;
                TwoLastDist = TwoStartDist;
                Mode = FindPointerTargets({ (i32)TwoStartMid.X, (i32)TwoStartMid.Y }).TouchActionNone ? TouchMode::TwoSimultaneous : TouchMode::TwoPending;
            }
        }

        void OnMove(Event* evt, u32 idx, u64 nowUs)
        {
            const Point32 pos = evt->Position;
            const u16 mods = evt->Modifiers;
            Contacts[idx].Position = pos;

            if (ContactCount == 1)
            {
                if (Mode == TouchMode::DirectDrag) { EmitMove(evt, pos, mods, nowUs); LastPos = pos; }
                else if (Mode == TouchMode::Pending)
                {
                    RecordHistory(pos, nowUs);
                    if (hypotf((f32)(pos.X - StartPos.X), (f32)(pos.Y - StartPos.Y)) >= c_scrollSlop)
                    {
                        Mode = TouchMode::Scrolling;
                        SentScroll = true;
                        EmitScroll(evt, pos, (f32)(StartPos.X - pos.X), (f32)(StartPos.Y - pos.Y), GesturePhase::Began, mods, nowUs);
                        LastPos = pos;
                    }
                }
                else if (Mode == TouchMode::Scrolling)
                {
                    RecordHistory(pos, nowUs);
                    const f32 dx = (f32)(LastPos.X - pos.X), dy = (f32)(LastPos.Y - pos.Y);
                    LastPos = pos;
                    if (dx != 0.0f || dy != 0.0f) EmitScroll(evt, pos, dx, dy, GesturePhase::Changed, mods, nowUs);
                }
                return;
            }

            if (ContactCount < 2 || !IsTwoFingerMode(Mode)) return;
            Vec2f mid;
            f32 dist = 0.0f;
            TwoFingerMetrics(mid, dist);
            const Point32 midPt = { (i32)mid.X, (i32)mid.Y };

            if (Mode == TouchMode::TwoPending)
            {
                if (fabsf(dist - TwoStartDist) >= c_pinchLockThreshold)
                {
                    Mode = TouchMode::TwoPinch;
                    TwoLastDist = TwoStartDist >= c_minPinchDist ? TwoStartDist : dist;
                }
                else if (hypotf(mid.X - TwoStartMid.X, mid.Y - TwoStartMid.Y) >= c_panLockThreshold)
                {
                    Mode = TouchMode::TwoPan;
                    TwoLastMid = TwoStartMid;
                }
            }
            if ((Mode == TouchMode::TwoPinch || Mode == TouchMode::TwoSimultaneous) && dist >= c_minPinchDist)
            {
                if (TwoLastDist < c_minPinchDist) TwoLastDist = dist;
                else if (const f32 mag = dist / TwoLastDist - 1.0f; fabsf(mag) >= 1e-4f)
                {
                    EmitMagnify(evt, midPt, mag, SentMagnify ? GesturePhase::Changed : GesturePhase::Began, mods, nowUs);
                    SentMagnify = true;
                    TwoLastDist = dist;
                }
            }
            if (Mode == TouchMode::TwoPan || Mode == TouchMode::TwoSimultaneous)
            {
                const f32 dx = TwoLastMid.X - mid.X, dy = TwoLastMid.Y - mid.Y;
                if (fabsf(dx) >= 0.01f || fabsf(dy) >= 0.01f)
                {
                    EmitScroll(evt, midPt, dx, dy, SentScroll ? GesturePhase::Changed : GesturePhase::Began, mods, nowUs);
                    SentScroll = true;
                    TwoLastMid = mid;
                }
            }
        }

        void OnUp(Event* evt, u32 idx, u64 nowUs)
        {
            const bool cancelled = evt->Kind == EventKind::TouchCancel;
            const Point32 liftPos = cancelled ? Contacts[idx].Position : evt->Position;
            const u16 mods = evt->Modifiers;
            for (u32 i = idx + 1; i < ContactCount; i++) Contacts[i - 1] = Contacts[i];
            ContactCount--;

            if (Mode == TouchMode::DirectDrag)
            {
                if (cancelled) CancelDirectDrag();
                else { EmitMove(evt, liftPos, mods, nowUs); EmitButton(evt, EventKind::PointerUp, liftPos, mods, nowUs); }
                Mode = TouchMode::Idle;
            }
            else if (Mode == TouchMode::Pending)
            {
                if (!cancelled)
                {
                    EmitMove(evt, liftPos, mods, nowUs);
                    EmitButton(evt, EventKind::PointerDown, liftPos, mods, nowUs);
                    EmitButton(evt, EventKind::PointerUp, liftPos, mods, nowUs);
                }
                Mode = TouchMode::Idle;
            }
            else if (Mode == TouchMode::Scrolling)
            {
                if (SentScroll) EmitScroll(evt, liftPos, 0.0f, 0.0f, cancelled ? GesturePhase::Cancelled : GesturePhase::Ended, mods, nowUs);
                if (Vec2f vel; !cancelled && !Settings::IsMotionReduced() && ComputeLaunchVelocity(nowUs, vel))
                {
                    Vel = vel;
                    MomentumActive = true;
                    MomentumPos = liftPos;
                    MomentumLastUs = nowUs;
                    MomentumModifiers = mods;
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                }
                SentScroll = false;
                Mode = TouchMode::Idle;
            }
            else if (IsTwoFingerMode(Mode) && ContactCount < 2)
            {
                const GesturePhase phase = cancelled ? GesturePhase::Cancelled : GesturePhase::Ended;
                const Point32 midPt = { (i32)TwoLastMid.X, (i32)TwoLastMid.Y };
                if (SentMagnify) EmitMagnify(evt, midPt, 0.0f, phase, mods, nowUs);
                if (SentScroll) EmitScroll(evt, midPt, 0.0f, 0.0f, phase, mods, nowUs);
                SentMagnify = SentScroll = false;
                Mode = ContactCount > 0 ? TouchMode::AfterMulti : TouchMode::Idle;
            }
            else if (Mode == TouchMode::AfterMulti && ContactCount == 0) Mode = TouchMode::Idle;
        }

        void StepMomentum(u64 nowUs)
        {
            const ElementID targetID = g_Context->Input.ScrollGesture.Active != 0 ? g_Context->Input.ScrollGesture.Active
                                                                                  : g_Context->Input.ScrollGesture.Handoff;
            Element* target = targetID != 0 ? GetElement(targetID) : nullptr;
            if (Settings::IsMotionReduced() || !target || !target->Internal.Scrollable) { StopMomentum(nullptr, nowUs); return; }

            bool canX = false, canY = false;
            CanElementScrollAxis(target, Vel.X, Vel.Y, &canX, &canY);
            if (!canX) Vel.X = 0.0f;
            if (!canY) Vel.Y = 0.0f;
            if (hypotf(Vel.X, Vel.Y) < c_momentumStopSpeed) { StopMomentum(nullptr, nowUs); return; }

            const f32 dt = nowUs > MomentumLastUs ? min((f32)(nowUs - MomentumLastUs) * 1e-6f, 0.05f) : 0.0f;
            MomentumLastUs = nowUs;
            if (dt <= 0.0f) { UI::RequestNextFrame(UI::FrameReason::Animation); return; }

            const f32 decay = expf(-c_momentumFriction * dt);
            const f32 step = (1.0f - decay) / c_momentumFriction;
            const f32 dx = Vel.X * step, dy = Vel.Y * step;
            Vel = { Vel.X * decay, Vel.Y * decay };

            if (hypotf(Vel.X, Vel.Y) < c_momentumStopSpeed)
            {
                if (fabsf(dx) >= 0.01f || fabsf(dy) >= 0.01f) EmitScroll(nullptr, MomentumPos, dx, dy, GesturePhase::Momentum, MomentumModifiers, nowUs);
                StopMomentum(nullptr, nowUs);
            }
            else
            {
                EmitScroll(nullptr, MomentumPos, dx, dy, GesturePhase::Momentum, MomentumModifiers, nowUs);
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }
        }
    };

    TouchState* CreateTouchState(SArena* arena) { return SArena_PushAndZeroStruct(arena, TouchState); }
    void ResetTouchState(TouchState* touch) { if (touch) *touch = {}; }

    void ResolveTouchEvents()
    {
        auto* ctx = g_Context;
        if (!ctx->RootElement || !ctx->Input.Touch) return;
        TouchState& t = *ctx->Input.Touch;
        const u64 nowUs = UI::GetFrameTimeUs();

        bool hadTouch = false;
        for (Event* evt = ctx->Input.Events.First; evt;)
        {
            Event* next = evt->Next;
            if (evt->Kind == EventKind::InputReset) { ResetTouchState(&t); evt = next; continue; }
            if (evt->Kind == EventKind::PointerDown || evt->Kind == EventKind::Scroll || evt->Kind == EventKind::Magnify)
            {
                t.StopMomentum(evt, nowUs);
                evt = next;
                continue;
            }
            if (evt->Kind != EventKind::TouchDown && evt->Kind != EventKind::TouchMove
                && evt->Kind != EventKind::TouchUp && evt->Kind != EventKind::TouchCancel)
            {
                evt = next;
                continue;
            }

            hadTouch = true;
            u32 idx = t.ContactCount;
            for (u32 i = 0; i < t.ContactCount; i++) if (t.Contacts[i].Id == evt->TouchId) { idx = i; break; }

            if (evt->Kind == EventKind::TouchDown) t.OnDown(evt, idx, nowUs);
            else if (evt->Kind == EventKind::TouchMove && idx < t.ContactCount) t.OnMove(evt, idx, nowUs);
            else if ((evt->Kind == EventKind::TouchUp || evt->Kind == EventKind::TouchCancel) && idx < t.ContactCount) t.OnUp(evt, idx, nowUs);

            ConsumeEvent(evt);
            evt = next;
        }
        if (t.MomentumActive && !hadTouch && t.ContactCount == 0) t.StepMomentum(nowUs);
    }
}
