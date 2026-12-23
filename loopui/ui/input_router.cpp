#include "loopui/pch.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/settings.h"
#include "loopui/platform/input/drop_internal.h"
#include <cmath>

namespace UI
{
    static bool EnterChildClip(const Element* el, Point32& position)
    {
        const Rect32 rect = Internal::WindowRect(el, el->Geometry.PaddingRect);
        const Transform32 visual = el->Geometry.CumulativeVisualTransform;
        if (!visual.IsIdentity())
        {
            if (visual.ScaleX == 0.0f || visual.ScaleY == 0.0f) return false;
            const ScrollOffset scroll = el->Geometry.CumulativeScrollTransform;
            const Point32 point = TransformPoint(position, scroll);
            position.X = (i32)floorf((point.X + 0.5f - visual.TranslateX) / visual.ScaleX) - scroll.TranslateX;
            position.Y = (i32)floorf((point.Y + 0.5f - visual.TranslateY) / visual.ScaleY) - scroll.TranslateY;
        }
        if (!PointInRect(position, rect)) return false;
        const Corners corners = InnerClipRadii(el);
        if (!corners.TopLeft && !corners.TopRight && !corners.BottomLeft && !corners.BottomRight) return true;
        const f32 x = (f32)(position.X - rect.Left) + 0.5f;
        const f32 y = (f32)(position.Y - rect.Top) + 0.5f;
        const f32 w = (f32)(rect.Right - rect.Left), h = (f32)(rect.Bottom - rect.Top);
        const bool left = x < w * 0.5f;
        const u16 radius = y < h * 0.5f ? (left ? corners.TopLeft : corners.TopRight) : (left ? corners.BottomLeft : corners.BottomRight);
        const f32 r = min((f32)radius, min(w, h) * 0.5f);
        const f32 dx = r - min(x, w - x), dy = r - min(y, h - y);
        return dx <= 0 || dy <= 0 || dx * dx + dy * dy <= r * r;
    }

    static bool EnterAncestorClips(const Element* el, Point32& position)
    {
        for (const Element* parent = VisualParentOf(el); parent; parent = VisualParentOf(parent))
            if (parent->Internal.ClipChildren) return EnterAncestorClips(parent, position) && EnterChildClip(parent, position);
        return true;
    }

    bool Internal::HitTest(const Element* el, Point32 position, Point32* local)
    {
        const Rect32 rect = HitRect(el);
        if (!el->HasTransformedClip && !PointInRect(position, rect)) return false;
        if (!EnterAncestorClips(el, position)) return false;
        if (el->HasTransformedClip && !PointInRect(position, rect)) return false;
        if (local) *local = TransformPoint(position, el->Geometry.CumulativeScrollTransform);
        return true;
    }

    namespace
    {
        using Internal::Context;
        using Internal::PointerState;
        using Internal::PointerDrag;
        using DragPhase = PointerDrag::Phase;
        using Internal::SetInputModality;
        using Internal::DropContext;
        using Internal::InputModality;
        using Internal::ScrollChildren;
        using Internal::g_Context;
        using Internal::DefersScrollExemptChildren;
        using Internal::ForEachChildInPaintOrder;
        using Internal::HitRect;

        S_FORCEINLINE bool IsMouseButton(::Input::PointerButton b)
        {
            return b >= ::Input::PointerButton::Left && b <= ::Input::PointerButton::Right;
        }

        S_FORCEINLINE u8 MouseButtonIndex(::Input::PointerButton b)
        {
            return (u8)b - (u8)::Input::PointerButton::Left;
        }

        template <typename Func> bool TraverseHitOrder(Element* root, Point32 position, Func&& visitor)
        {
            if (!root) return true;
            Point32 childPosition = position;
            if (Internal::MayRouteToChildren(root) && (!root->Internal.ClipChildren || EnterChildClip(root, childPosition)))
            {
                auto descend = [&](Element* child) { return TraverseHitOrder(child, childPosition, visitor); };
                if (DefersScrollExemptChildren(root))
                {
                    if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::Exempt, descend)) return false;
                    if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::Scrolled, descend)) return false;
                }
                else if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::All, descend)) return false;
            }
            return visitor(root, position);
        }

        bool IsHoverInputAllowed(const Element* element)
        {
            if (!element) return false;
            const auto& input = g_Context->Input;
            if (!input.RoutingValid) return !element->State.FloatingRootID.IsValid();
            for (u8 button = 0; button < PointerState::MOUSE_BUTTON_COUNT; button++)
            {
                const ElementID id = input.ActiveID[button];
                if (!id.IsValid()) continue;
                if (Element* active = GetElement(id))
                    if (element->State.FloatingRootID == active->State.FloatingRootID) return true;
            }
            const Element* hover = input.HoverTarget;
            return element->State.FloatingRootID == (hover ? hover->State.FloatingRootID : ElementID{});
        }

        struct PointerTargets { Element* Hover = nullptr; Element* Press = nullptr; Element* Scroll = nullptr; bool TouchActionNone = false; };

        bool HasTouchActionNone(Element* el)
        {
            for (Element* cur = el; cur; cur = VisualParentOf(cur))
                if (cur->Behavior.TouchActionNone) return true;
            return false;
        }

        void TrackMouseButtonEdge(const Event& evt)
        {
            if (!IsMouseButton(evt.PointerButton)) return;
            auto& edges = g_Context->Input.Mouse[MouseButtonIndex(evt.PointerButton)];
            if (evt.Kind == EventKind::PointerDown) { edges.Pressed = true; edges.Down = true; }
            if (evt.Kind == EventKind::PointerUp) edges.Down = false;
        }

        void LinkEvent(Event* e, Event* before)
        {
            auto& q = g_Context->Input.Events;
            if (before)
            {
                e->Prev = before->Prev;
                e->Next = before;
                if (before->Prev) before->Prev->Next = e;
                else q.First = e;
                before->Prev = e;
            }
            else
            {
                e->Prev = q.Last;
                e->Next = nullptr;
                if (q.Last) q.Last->Next = e;
                else q.First = e;
                q.Last = e;
            }
            q.Count++;
        }

        PointerTargets FindPointerTargets(Point32 position)
        {
            PointerTargets targets;
            Element* root = g_Context->RootElement;
            bool inAppBarControl = false;
            for (u32 i = 0; i < g_Context->AppBar.ControlCount; i++)
                if (PointInRect(position, g_Context->AppBar.ControlAreas[i])) { inAppBarControl = true; break; }

            TraverseHitOrder(root, position,
                [&](Element* el, Point32 point)
                {
                    const auto& b = el->Behavior;
                    if (el == root || !Internal::ParticipatesInPointerRouting(el)) return true;
                    if (!PointInRect(point, HitRect(el))) return true;
                    if (inAppBarControl && el->State.FloatingRootID == el->ID && VisualParentOf(el) == root && (b.MouseClickable || b.Hoverable))
                        return true;
                    if (b.TouchActionNone && !targets.Hover) targets.TouchActionNone = true;
                    if (!Internal::IsPointerTarget(el)) return true;
                    if (!targets.Hover) targets.Hover = el;
                    if (!targets.Press && b.MouseClickable) targets.Press = el;
                    if (!targets.Scroll && el->Internal.Scrollable && el->State.FloatingRootID == targets.Hover->State.FloatingRootID)
                        targets.Scroll = el;
                    return !(targets.Press && targets.Scroll);
                });
            if (!targets.TouchActionNone && HasTouchActionNone(targets.Hover ? targets.Hover : targets.Scroll))
                targets.TouchActionNone = true;
            return targets;
        }

        enum ScrollEnd : u8 { ScrollAtTop = 1, ScrollAtBottom = 2, ScrollAtLeft = 4, ScrollAtRight = 8 };

        ScrollAxes ScrollAxesForDelta(const Element& el, f32 dx, f32 dy, bool containEdges = false)
        {
            const auto accepts = [containEdges](f32 delta, bool atStart, bool atEnd)
            {
                if (delta == 0.0f) return false;
                if (containEdges) return !(atStart && atEnd);
                return delta < 0.0f ? !atStart : !atEnd;
            };

            ScrollAxes axes = ScrollAxes::None;
            if (el.OwnsScroll)
            {
                const auto overflow = el.Geometry.OverflowSize;
                if (accepts(dx, el.Scroll.TargetX <= 0.0f, el.Scroll.TargetX >= (f32)overflow.Width)) axes = axes | ScrollAxes::Horizontal;
                if (accepts(dy, el.Scroll.TargetY <= 0.0f, el.Scroll.TargetY >= (f32)overflow.Height)) axes = axes | ScrollAxes::Vertical;
            }
            else
            {
                if (accepts(dx, el.ScrollEnds & ScrollAtLeft, el.ScrollEnds & ScrollAtRight)) axes = axes | ScrollAxes::Horizontal;
                if (accepts(dy, el.ScrollEnds & ScrollAtTop, el.ScrollEnds & ScrollAtBottom)) axes = axes | ScrollAxes::Vertical;
            }
            return axes;
        }

        void InsertLogicalEventBefore(Event* before, const Event& evt)
        {
            auto* ctx = g_Context;
            Event* e = SArena_PushCopy<Event>(ctx->FrameContext->Arena, &evt, 1);
            e->Next = e->Prev = nullptr;
            if (e->Kind == EventKind::MouseMove) ctx->Input.Position = e->Position;
            TrackMouseButtonEdge(*e);
            LinkEvent(e, before);
        }

        Element* ChainScrollTarget(const PointerTargets& targets, const Event& evt)
        {
            if (!targets.Scroll) return nullptr;
            const ElementID floating = targets.Hover ? targets.Hover->State.FloatingRootID : ElementID{};
            for (Element* el = targets.Scroll; el; el = VisualParentOf(el))
            {
                if (!el->Internal.Scrollable) continue;
                if (el->State.FloatingRootID != floating) break;
                const WheelDelta delta = el->OwnsScroll ? ResolveWheelDelta(evt, ScrollableAxes(el))
                                                       : WheelDelta{ evt.ScrollDeltaX, evt.ScrollDeltaY };
                if (ScrollAxesForDelta(*el, delta.X, delta.Y, !el->Behavior.ScrollChaining) != ScrollAxes::None) return el;
            }
            return targets.Scroll;
        }

        Element* ActiveGestureTarget(ElementID id, bool requireScrollable)
        {
            if (!id.IsValid()) return nullptr;
            Element* el = GetElement(id);
            if (!el || el->State.LastFrameUsed + 1 < g_Context->CurrentFrame) return nullptr;
            if (requireScrollable && !el->Internal.Scrollable) return nullptr;
            return el;
        }

        template <typename ResolveFn, typename FallbackFn>
        Element* RouteGesture(PointerState::GestureLatch& latch, ::Input::GesturePhase phase, bool requireScrollable, bool allowLatch,
            ResolveFn&& resolve, FallbackFn&& endFallback)
        {
            using ::Input::GesturePhase;
            switch (phase)
            {
            case GesturePhase::None:
                latch.Reset();
                return resolve();
            case GesturePhase::Began:
            {
                latch.Reset();
                Element* target = resolve();
                if (allowLatch) latch.Active = target ? target->ID : ElementID{};
                return target;
            }
            case GesturePhase::Changed:
            {
                latch.Handoff = {};
                latch.InMomentum = false;
                Element* target = ActiveGestureTarget(latch.Active, requireScrollable);
                if (!target) { target = resolve(); if (allowLatch) latch.Active = target ? target->ID : ElementID{}; }
                return target;
            }
            case GesturePhase::Momentum:
            {
                latch.InMomentum = true;
                Element* target = ActiveGestureTarget(latch.Active, requireScrollable);
                if (!target && latch.Handoff.IsValid())
                {
                    target = ActiveGestureTarget(latch.Handoff, requireScrollable);
                    if (target) latch.Active = target->ID;
                }
                latch.Handoff = {};
                if (!target) { target = resolve(); if (allowLatch) latch.Active = target ? target->ID : ElementID{}; }
                return target;
            }
            case GesturePhase::Ended:
            {
                Element* target = ActiveGestureTarget(latch.Active, requireScrollable);
                if (!target) target = endFallback();
                latch.Handoff = latch.InMomentum ? ElementID{} : latch.Active;
                latch.Active = {};
                latch.InMomentum = false;
                return target;
            }
            case GesturePhase::Cancelled:
            {
                Element* target = ActiveGestureTarget(latch.Active, requireScrollable);
                if (!target) target = endFallback();
                latch.Reset();
                return target;
            }
            }
            return nullptr;
        }

        bool EligibleDragSource(const Element* src)
        {
            return src && src->Behavior.Draggable && src->Behavior.MouseClickable && !src->Behavior.Disabled
                   && src->State.LastFrameUsed + 1 >= g_Context->CurrentFrame;
        }

        void BeginDragPress(PointerState& input, Event& press)
        {
            auto& drag = input.Drag;
            const Element* source = GetElement(press.TargetID);
            if (drag.Held() || !EligibleDragSource(source)) return;
            auto* prior = drag.Ended() ? SArena_PushCopy<PointerDrag>(GetArena(), &drag, 1) : drag.Earlier;
            drag = {};
            drag.Earlier = prior;
            drag.PressEvent = &press;
            drag.SourceID = press.TargetID;
            input.ActiveID[0] = drag.SourceID;
            drag.PressPosition = drag.Position = press.Position;
            drag.Threshold = source->Behavior.DragThreshold;
            drag.State = drag.Threshold ? DragPhase::Pressed : DragPhase::Dragging;
            drag.Started = !drag.Threshold;
        }

        void AdvanceDrag(PointerDrag& drag, Event& evt, DragSample*& tail)
        {
            const bool release = evt.Kind == EventKind::PointerUp;
            if (drag.State == DragPhase::Pressed)
            {
                const auto slop = GetEnvironment().DragThreshold;
                const i64 dx = (i64)evt.Position.X - drag.PressPosition.X;
                const i64 dy = (i64)evt.Position.Y - drag.PressPosition.Y;
                if (std::abs(dx) <= slop.Width && std::abs(dy) <= slop.Height)
                {
                    if (release) drag = { .Earlier = drag.Earlier };
                    return;
                }
                drag.State = DragPhase::Dragging;
                drag.Started = true;
            }

            auto* sample = SArena_Push<DragSample>(GetArena());
            sample->Position = drag.Position = evt.Position;
            if (tail) tail->Next = sample;
            else drag.Samples = sample;
            tail = sample;
            if (release)
            {
                evt.SuppressClick = drag.Threshold;
                drag.State = DragPhase::Released;
            }
        }

        const PointerDrag* FindDrag(const PointerState& input, ElementID id)
        {
            for (const PointerDrag* drag = &input.Drag; drag; drag = drag->Earlier)
                if ((drag->State == DragPhase::Dragging || drag->Ended()) && (!id.IsValid() || drag->SourceID == id)) return drag;
            return nullptr;
        }

        void RoutePointerInput()
        {
            auto* ctx = g_Context;
            auto& input = ctx->Input;
            input.RoutingValid = false;
            input.HoverTarget = nullptr;
            input.PressTargetID = input.ScrollTargetID = {};
            if (!ctx->RootElement) return;

            input.RoutingValid = true;
            Point32 resolvedAt = input.Position;
            PointerTargets targets = FindPointerTargets(resolvedAt);
            input.HoverTarget = targets.Hover;
            input.PressTargetID = targets.Press ? targets.Press->ID : ElementID{};
            input.ScrollTargetID = targets.Scroll ? targets.Scroll->ID : ElementID{};

            auto targetsAt = [&](Point32 pos) -> const PointerTargets&
            {
                if (pos.X != resolvedAt.X || pos.Y != resolvedAt.Y) { resolvedAt = pos; targets = FindPointerTargets(pos); }
                return targets;
            };

            if (input.Drag.Held() && !EligibleDragSource(GetElement(input.Drag.SourceID))) CancelDrag(input.Drag.SourceID);
            DragSample* tail = nullptr;
            ElementID routedActive[PointerState::MOUSE_BUTTON_COUNT];
            memcpy(routedActive, input.ActiveID, sizeof(routedActive));

            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (input.Drag.Held())
                {
                    if (evt->Kind == EventKind::InputReset || evt->Action == Input::Builtins::Cancel)
                    {
                        CancelDrag(input.Drag.SourceID);
                        routedActive[0] = {};
                    }
                    else if (evt->Kind == EventKind::MouseMove || (evt->Kind == EventKind::PointerUp && evt->PointerButton == ::Input::PointerButton::Left))
                        AdvanceDrag(input.Drag, *evt, tail);
                }
                if (evt->Kind == EventKind::InputReset) { memset(routedActive, 0, sizeof(routedActive)); input.ResetGestures(); continue; }
                if (evt->Kind == EventKind::Scroll)
                {
                    const bool hasDelta = evt->ScrollDeltaX != 0.0f || evt->ScrollDeltaY != 0.0f;
                    Element* target = RouteGesture(input.ScrollGesture, evt->GesturePhase, true, hasDelta,
                        [&]() { return ChainScrollTarget(targetsAt(evt->Position), *evt); },
                        [&]() { return targetsAt(evt->Position).Scroll; });
                    evt->TargetID = target ? target->ID : ElementID{};
                    continue;
                }
                if (evt->Kind == EventKind::Magnify)
                {
                    auto resolveMagnify = [&]() { const PointerTargets& hit = targetsAt(evt->Position); return hit.Scroll ? hit.Scroll : hit.Hover; };
                    Element* target = RouteGesture(input.MagnifyGesture, evt->GesturePhase, false, true, resolveMagnify, resolveMagnify);
                    evt->TargetID = target ? target->ID : ElementID{};
                    continue;
                }
                if (!IsMouseButton(evt->PointerButton) || (evt->Kind != EventKind::PointerDown && evt->Kind != EventKind::PointerUp)) continue;
                if (evt->Kind == EventKind::PointerDown) { SetInputModality(InputModality::Pointer); input.ResetGestures(); }

                const u8 btnIdx = MouseButtonIndex(evt->PointerButton);
                if (evt->Kind == EventKind::PointerUp && routedActive[btnIdx].IsValid())
                {
                    evt->TargetID = routedActive[btnIdx];
                    routedActive[btnIdx] = {};
                    continue;
                }
                Element* target = targetsAt(evt->Position).Press;
                evt->TargetID = target ? target->ID : ElementID{};
                if (evt->Kind == EventKind::PointerDown)
                {
                    routedActive[btnIdx] = evt->TargetID;
                    if (btnIdx == 0)
                    {
                        tail = nullptr;
                        BeginDragPress(input, *evt);
                    }
                }
            }
        }

        Element* FindDropTarget(Point32 position, u32 offeredKinds, Element** outHit = nullptr)
        {
            Element* root = g_Context->RootElement;
            if (outHit) *outHit = nullptr;
            if (!root) return nullptr;
            Element* hit = FindPointerTargets(position).Hover;
            if (outHit) *outHit = hit;
            if (!offeredKinds) return nullptr;
            for (Element* el = hit; el && el != root; el = VisualParentOf(el))
                if (el->Behavior.Droppable && !el->Behavior.Disabled && (el->Behavior.DropKinds & offeredKinds) != 0 && Internal::HitTest(el, position))
                    return el;
            return nullptr;
        }

        ElementID UpdateDropTarget(bool syncElementState)
        {
            auto& drop = g_Context->Drop;
            const ElementID prev = drop.TargetID;
            Element* hit = nullptr;
            Element* target = drop.Active ? FindDropTarget(drop.Position, drop.Summary.Kinds, &hit) : nullptr;
            drop.TargetID = target ? target->ID : ElementID{};
            drop.TargetKinds = target ? target->Behavior.DropKinds : 0u;
            drop.HitID = hit ? hit->ID : ElementID{};
            if (syncElementState && drop.TargetID != prev)
            {
                if (Element* old = GetElement(prev)) old->State.IsDropTarget = false;
                if (target) target->State.IsDropTarget = true;
            }
            return prev;
        }

        void ResolveDropInput()
        {
            auto& drop = g_Context->Drop;
            const ElementID prev = drop.TargetID;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                switch (evt->Kind)
                {
                case EventKind::DropEnter: drop.Active = true; drop.Summary = evt->DropSummary; drop.Position = evt->Position; break;
                case EventKind::DropMove:  drop.Position = evt->Position; break;
                case EventKind::DropLeave: drop.Active = false; break;
                case EventKind::Drop:
                {
                    drop.Active = false;
                    drop.Position = evt->Position;
                    Element* target = evt->DropPayload ? FindDropTarget(evt->Position, evt->DropPayload->Kinds) : nullptr;
                    drop.DroppedID = target ? target->ID : ElementID{};
                    drop.Payload = target ? evt->DropPayload : nullptr;
                    break;
                }
                default: continue;
                }
                drop.EventsRead++;
                ConsumeEvent(evt);
            }
            if (!drop.Active) drop.Summary = {};
            UpdateDropTarget(false);
            if (drop.TargetID != prev || drop.DroppedID.IsValid()) UI::RequestNextFrame(UI::FrameReason::Input);
        }

        bool MultiPress(const PointerState& input, u8 button, ElementID id, u32 count)
        {
            constexpr i32 c_multiClickDistanceSq = 10 * 10;
            for (u32 i = 0; i < count; ++i)
                if (input.PressIDHistory[button][i] != id) return false;
            for (u32 i = 0; i + 1 < count; ++i)
            {
                if (input.PressTimestampHistory[button][i] - input.PressTimestampHistory[button][i + 1] > input.DoubleClickTimeUs) return false;
                const i32 dx = input.PressPositionHistory[button][i].X - input.PressPositionHistory[button][i + 1].X;
                const i32 dy = input.PressPositionHistory[button][i].Y - input.PressPositionHistory[button][i + 1].Y;
                if (dx * dx + dy * dy >= c_multiClickDistanceSq) return false;
            }
            return true;
        }

        S_NOINLINE void ProcessPointerAndScrollEvents(
            PointerState& input, Element* element, ElementResult& result, bool activates, i8& hoverAllowedCache)
        {
            const auto& elFlags = element->Behavior;
            const bool isClickable = elFlags.MouseClickable;
            auto hoverAllowed = [&]() -> bool
            {
                if (hoverAllowedCache < 0) hoverAllowedCache = IsHoverInputAllowed(element) ? 1 : 0;
                return hoverAllowedCache != 0;
            };

            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                bool taken = false;
                result.Modifiers |= evt->Modifiers;
                if (evt->Kind == EventKind::InputReset)
                    for (ElementID& active : input.ActiveID)
                        if (active == element->ID) active = {};

                const bool isMouse = IsMouseButton(evt->PointerButton);
                const bool needsGeometry = isMouse || evt->Kind == EventKind::Scroll;
                Point32 evtMouse = {};
                const bool inBounds = needsGeometry && Internal::HitTest(element, evt->Position, &evtMouse);

                const u8 btnIdx = isMouse ? MouseButtonIndex(evt->PointerButton) : 0;
                const bool pointerTargetsElement = !needsGeometry || !input.RoutingValid || evt->TargetID == element->ID;

                if (isClickable && isMouse && pointerTargetsElement)
                {
                    if (evt->Kind == EventKind::PointerDown && inBounds && hoverAllowed())
                    {
                        if (activates)
                        {
                            if (!input.HoverSuppressed) input.HotID = element->ID;
                            input.ActiveID[btnIdx] = element->ID;
                            result.Flags |= (LeftPressed << btnIdx);
                            result.PressPosition = evtMouse;
                            for (u32 i = PointerState::PRESS_HISTORY_DEPTH - 1; i > 0; --i)
                            {
                                input.PressIDHistory[btnIdx][i] = input.PressIDHistory[btnIdx][i - 1];
                                input.PressTimestampHistory[btnIdx][i] = input.PressTimestampHistory[btnIdx][i - 1];
                                input.PressPositionHistory[btnIdx][i] = input.PressPositionHistory[btnIdx][i - 1];
                            }
                            input.PressIDHistory[btnIdx][0] = element->ID;
                            input.PressTimestampHistory[btnIdx][0] = evt->TimestampUs;
                            input.PressPositionHistory[btnIdx][0] = evtMouse;
                        }
                        taken = true;
                    }
                    else if (evt->Kind == EventKind::PointerUp && input.ActiveID[btnIdx] == element->ID)
                    {
                        input.ActiveID[btnIdx] = {};
                        if (!inBounds) input.HotID = {};
                        if (activates)
                        {
                            result.Flags |= (LeftReleased << btnIdx);
                            if (evt->SuppressClick) input.PressIDHistory[btnIdx][0] = {};
                            else if (inBounds)
                            {
                                result.Flags |= (LeftClicked << btnIdx);
                                input.Mouse[btnIdx].Clicked = true;
                                if (MultiPress(input, btnIdx, element->ID, 2)) result.Flags |= (LeftDoubleClicked << btnIdx);
                                if (MultiPress(input, btnIdx, element->ID, 3)) result.Flags |= (LeftTripleClicked << btnIdx);
                            }
                        }
                        taken = true;
                    }
                }

                if (element->Internal.Scrollable && evt->Kind == EventKind::Scroll && pointerTargetsElement
                    && (input.RoutingValid || (inBounds && hoverAllowed())))
                {
                    result.ScrollX += ScrollPixelsFromDelta(evt->ScrollDeltaX, evt->ScrollUnit);
                    result.ScrollY += ScrollPixelsFromDelta(evt->ScrollDeltaY, evt->ScrollUnit);
                    taken = true;
                }

                if (taken) ConsumeEvent(evt);
            }
        }
    }

    namespace Internal
    {
        void SetInputModality(InputModality modality)
        {
            if (g_Context->Input.Modality == modality) return;
            g_Context->Input.Modality = modality;
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        struct TouchState
        {
            using GesturePhase = ::Input::GesturePhase;

            struct Vec2f { f32 X = 0.0f, Y = 0.0f; };
            struct Contact { u32 Id = 0; Point32 Position = {}; };
            struct Sample { Point32 Position = {}; u64 TimeUs = 0; };

            enum class TouchMode : u8
            {
                Idle = 0, Pending, Scrolling, DirectDrag,
                TwoPending, TwoPinch, TwoPan, TwoSimultaneous, AfterMulti,
            };

            static constexpr u32 c_maxContacts = 8, c_maxHistory = 16;
            static constexpr f32 c_scrollSlop = 8.0f, c_minPinchDist = 12.0f;
            static constexpr f32 c_pinchLockThreshold = 14.0f, c_panLockThreshold = 12.0f;
            static constexpr f32 c_momentumMinSpeed = 100.0f, c_momentumMaxSpeed = 6000.0f;
            static constexpr f32 c_momentumStopSpeed = 15.0f, c_momentumFriction = 1.85f;
            static constexpr u64 c_velocityWindowUs = 55'000, c_velocityStaleUs = 80'000, c_carryWindowUs = 300'000;

            static bool IsTwoFingerMode(TouchMode m)
            {
                return m == TouchMode::TwoPending || m == TouchMode::TwoPinch || m == TouchMode::TwoPan || m == TouchMode::TwoSimultaneous;
            }

            static void Emit(Event* before, ::Input::Event src, Point32 pos, u16 mods, u64 nowUs)
            {
                Event e = {};
                static_cast<::Input::Event&>(e) = src;
                e.Position = pos;
                e.Modifiers = mods;
                e.TimestampUs = nowUs;
                InsertLogicalEventBefore(before, e);
            }

            static void EmitMove(Event* before, Point32 pos, u16 mods, u64 nowUs) { Emit(before, { .Kind = EventKind::MouseMove }, pos, mods, nowUs); }

            static void EmitButton(Event* before, EventKind kind, Point32 pos, u16 mods, u64 nowUs)
            {
                Emit(before, { .Kind = kind, .PointerButton = ::Input::PointerButton::Left }, pos, mods, nowUs);
            }

            static void EmitScroll(Event* before, Point32 pos, f32 dx, f32 dy, GesturePhase phase, u16 mods, u64 nowUs)
            {
                Emit(before, { .Kind = EventKind::Scroll, .ScrollDeltaX = dx, .ScrollDeltaY = dy, .ScrollUnit = ::Input::ScrollUnit::Pixel, .GesturePhase = phase }, pos, mods, nowUs);
            }

            static void EmitMagnify(Event* before, Point32 pos, f32 delta, GesturePhase phase, u16 mods, u64 nowUs)
            {
                Emit(before, { .Kind = EventKind::Magnify, .GesturePhase = phase, .MagnifyDelta = delta }, pos, mods, nowUs);
            }

            static void CancelDirectDrag()
            {
                PointerState& input = g_Context->Input;
                for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++) { input.ActiveID[k] = {}; input.Mouse[k] = {}; }
                if (input.Drag.SourceID.IsValid()) CancelDrag(input.Drag.SourceID);
            }

            Contact Contacts[c_maxContacts] = {};
            u32 ContactCount = 0;
            TouchMode Mode = TouchMode::Idle;
            Point32 StartPos = {}, LastPos = {};
            bool SentScroll = false, SentMagnify = false;

            f32 TwoStartDist = 0.0f, TwoLastDist = 0.0f;
            Vec2f TwoStartMid = {}, TwoLastMid = {};

            Sample History[c_maxHistory] = {};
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
                auto sample = [&](u32 back) -> const Sample& { return History[(HistoryHead + c_maxHistory - 1 - back) % c_maxHistory]; };
                const Sample& newest = sample(0);
                if (nowUs < newest.TimeUs || (nowUs - newest.TimeUs) > c_velocityStaleUs) return false;

                f32 sumDx = 0.0f, sumDy = 0.0f, sumDt = 0.0f;
                for (u32 back = 0; back + 1 < HistoryCount; back++)
                {
                    const Sample &b = sample(back), &a = sample(back + 1);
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
                const ElementID targetID = g_Context->Input.ScrollGesture.Active.IsValid() ? g_Context->Input.ScrollGesture.Active
                                                                                           : g_Context->Input.ScrollGesture.Handoff;
                Element* target = GetElement(targetID);
                if (Settings::IsMotionReduced() || !target || !target->Internal.Scrollable) { StopMomentum(nullptr, nowUs); return; }

                const ScrollAxes axes = ScrollAxesForDelta(*target, Vel.X, Vel.Y);
                if (!HasAxis(axes, ScrollAxes::Horizontal)) Vel.X = 0.0f;
                if (!HasAxis(axes, ScrollAxes::Vertical)) Vel.Y = 0.0f;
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

        namespace
        {
            void ResetTouchState(TouchState* touch) { if (touch) *touch = {}; }

            void ResetPointer(PointerState& input)
            {
                for (ElementID& active : input.ActiveID) active = {};
                for (PointerState::MouseEdges& edges : input.Mouse) edges = {};
                input.ResetGestures();
                ResetTouchState(input.Touch);
                input.HoverSuppressed = false;
            }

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

        static void DeferKeyboardAfter(Event* last)
        {
            auto& deferred = g_Context->Nav.DeferredEvents;
            for (Event* evt = g_Context->Input.Events.Last; evt != last;)
            {
                Event* prev = evt->Prev;
                if (evt->Kind == EventKind::Key || evt->Kind == EventKind::Text)
                {
                    SArray_Push(&deferred, static_cast<const ::Input::Event&>(*evt));
                    ConsumeEvent(evt);
                }
                evt = prev;
            }
            if (deferred.Count) UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void InitInput(SArena* permanentArena)
        {
            g_Context->Nav.DeferredEvents = SArray_Make<::Input::Event>(permanentArena);
            g_Context->Input.Touch = SArena_Push<TouchState>(permanentArena);
        }

        void DestroyInput(Context* ctx)
        {
            for (u32 i = 0; i < ctx->Drop.FrameDropCount; ++i) ::Input::Internal::Drop::Release(ctx->Drop.FrameDrops[i]);
            ctx->Drop.FrameDropCount = 0;
        }

        void BeginFrameInput(u32 doubleClickTimeMs)
        {
            auto* ctx = g_Context;
            auto& input = ctx->Input;
            auto& drop = ctx->Drop;

            input.DoubleClickTimeUs = (u64)doubleClickTimeMs * 1000;
            input.Events = {};
            ctx->Nav.Boundary = nullptr;
            auto& deferred = ctx->Nav.DeferredEvents;
            while (deferred.Count) PushEvent(SArray_Pop(&deferred));

            input.HotID = {};
            ctx->FrameCursor = Cursor::Arrow;
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                if (input.ActiveID[k].IsValid() && !input.Mouse[k].Down) input.ActiveID[k] = {};
            for (PointerState::MouseEdges& edges : input.Mouse)
            {
                edges.Pressed = false;
                edges.Clicked = false;
            }

            input.Drag.BeginFrame();
            for (u32 i = 0; i < drop.FrameDropCount; ++i) ::Input::Internal::Drop::Release(drop.FrameDrops[i]);
            drop.FrameDropCount = 0;
            drop.Payload = nullptr;
            drop.DroppedID = {};

            input.RoutingValid = false;
            input.HoverTarget = nullptr;
            input.PressTargetID = input.ScrollTargetID = {};
            input.UnconsumedEventMask = 0;
            input.FrameModifiers = 0;
        }

        static bool IsKeyboardBoundary(Input::ActionHandle action, bool active)
        {
            using namespace Input::Builtins;
            if (action == FocusNext || action == FocusPrevious || action == Cancel || action == ReleaseKeyboardCapture
                || action == Accept || action == ContextMenu || action == FocusMenuBar) return true;
            if (active) return false;
            return action == Activate || action == MoveCharacterNext || action == MoveCharacterPrevious
                || action == MoveDown || action == MoveUp;
        }

        static bool IsSpacePress(const Event& event)
        {
            return event.Action == Input::Builtins::Activate && event.KeyPhase == ::Input::KeyPhase::Press;
        }

        static Event* SpaceText(const Event* space)
        {
            Event* text = space->Next;
            return text && text->Kind == EventKind::Text && text->CodePoint == u' ' ? text : nullptr;
        }

        static bool FocusAcceptsText()
        {
            const KeyboardFocusInfo focus = GetKeyboardFocus();
            const Element* target = focus.State == KeyboardFocusState::Active ? GetElement(focus.TargetID) : nullptr;
            return target && target->Behavior.AcceptsText;
        }

        void ResolveKeyEvents()
        {
            const bool active = GetKeyboardFocus().State == KeyboardFocusState::Active;
            const bool acceptsText = FocusAcceptsText();
            bool hasWork = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Key && evt->Kind != EventKind::Text && evt->Kind != EventKind::InputReset) continue;
                if (Input::Internal::CaptureEvent(*evt)) { ConsumeEvent(evt); continue; }
                if (evt->Kind == EventKind::Key && evt->KeyPhase != ::Input::KeyPhase::Release)
                {
                    const auto action = Input::Internal::ResolveAction(evt->Key, evt->Modifiers, evt->KeyPhase);
                    if (action && acceptsText && evt->IsTextKey() && Input::GetScope(action) == Input::ActionScope::Global) continue;
                    evt->Action = action;
                    if (IsSpacePress(*evt)) g_Context->Nav.SpaceScrolls = false;
                }
                if (evt->Action && IsKeyboardBoundary(evt->Action, active))
                {
                    if (hasWork) evt = evt->Prev;
                    else
                    {
                        g_Context->Nav.Boundary = evt;
                        if (evt->Action == Input::Builtins::Activate)
                            if (Event* text = SpaceText(evt)) evt = text;
                    }
                    DeferKeyboardAfter(evt);
                }
                else if (evt->Kind == EventKind::Text || evt->Action)
                {
                    hasWork = true;
                }
            }
        }

        void BeginBuildInput()
        {
            auto* ctx = g_Context;
            auto& input = ctx->Input;
            ResolveTouchEvents();
            RoutePointerInput();
            ResolveDropInput();
            ProcessKeyboardNavFocus();
            input.UnconsumedEventMask = 0;
            input.FrameModifiers = 0;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                input.UnconsumedEventMask |= (1u << (u8)evt->Kind);
                input.FrameModifiers |= evt->Modifiers;
            }
        }

        void SyncElementInput(Element* element)
        {
            auto* ctx = g_Context;
            const auto& flags = element->Behavior;
            element->State.IsDropTarget = ctx->Drop.Active && ctx->Drop.TargetID == element->ID
                && flags.Droppable && !flags.Disabled && (flags.DropKinds & ctx->Drop.Summary.Kinds) != 0;

            if (ctx->Input.Drag.SourceID == element->ID && !EligibleDragSource(element)) CancelDrag(element->ID);
        }

        Element* KeyScrollTarget(const Element* scroller)
        {
            const KeyboardFocusInfo focus = GetKeyboardFocus();
            Element* element = focus.State != KeyboardFocusState::None ? GetElement(focus.TargetID) : nullptr;
            if (!element) element = GetElement(g_Context->Input.ScrollTargetID);
            for (; element; element = VisualParentOf(element))
                if (element == scroller || (element->OwnsScroll && element->Internal.Scrollable)) return element;
            return nullptr;
        }

        bool ResolveScrollKey(const Event& event, f32 viewportHeight, ScrollKey* key)
        {
            if (!event.Action) return false;
            auto move = Input::Internal::GetCommand(event.Action).Navigate;
            if (event.Action == Input::Builtins::Activate)
            {
                if (IsSpacePress(event)) g_Context->Nav.SpaceScrolls = true;
                if (!g_Context->Nav.SpaceScrolls) return false;
                move = { true, Input::Unit::Page, 0, 1 };
            }
            if (!move.Valid || move.DeltaUnit == Input::Unit::Word || ArrowFocusTarget(event)) return false;
            if (move.DeltaUnit != Input::Unit::Page && FocusAcceptsText()) return false;

            *key = {};
            if (move.DeltaUnit == Input::Unit::Line || move.DeltaUnit == Input::Unit::Document)
            {
                key->Edge = move.DeltaX < 0 ? -1 : 1;
                return true;
            }
            if (event.Modifiers & ~::Input::Modifier::Shift) return false;

            const f32 step = ScrollPixelsFromDelta(1.0f, ::Input::ScrollUnit::Line);
            if (move.DeltaUnit == Input::Unit::Page) key->Y = move.DeltaY * max(viewportHeight * 0.875f, step);
            else *key = { move.DeltaX * step, move.DeltaY * step };
            return true;
        }

        void FinishBuildInput()
        {
            auto* ctx = g_Context;
            MoveArrowFocus();
            const Element* target = KeyScrollTarget();
            for (Event* evt = nullptr; target && NextEvent(&evt);)
            {
                ScrollKey key = {};
                if (!ResolveScrollKey(*evt, (f32)(target->Geometry.ContentRect.Bottom - target->Geometry.ContentRect.Top), &key)) continue;
                f32 y = target->Scroll.TargetY + key.Y;
                if (key.Edge) y = key.Edge < 0 ? 0.0f : (f32)target->Geometry.OverflowSize.Height;
                ScrollTo(target->ID, { (i32)(target->Scroll.TargetX + key.X), (i32)y });
                ConsumeEvent(evt);
            }

            if (ctx->Input.Mouse[0].Pressed && !ctx->Input.ActiveID[0].IsValid()) ClearKeyboardFocus();
        }

        void UpdatePostLayoutDrop()
        {
            if (g_Context->Drop.Active && UpdateDropTarget(true) != g_Context->Drop.TargetID)
                UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void RetireElementInput(ElementID id)
        {
            Internal::UnregisterScrollRectHandler(id);
            RetireElementFocus(id);
            auto& input = g_Context->Input;
            if (input.Drag.SourceID == id) CancelDrag(id);
            if (input.HotID == id) input.HotID = {};
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                if (input.ActiveID[k] == id) input.ActiveID[k] = {};
        }
    }

    f32 Internal::DragScrollStep(i32 start, i32 end, i32 pointer, i32 edge, u16 speed)
    {
        i32 depth = 0;
        if (pointer < start + edge) depth = -min(edge, start + edge - pointer);
        else if (pointer > end - edge) depth = min(edge, pointer - (end - edge));
        if (depth == 0) return 0.0f;
        const f32 step = (f32)Sp(speed) * (f32)depth / (f32)edge * GetFrameDeltaMs() / 1000.0f;
        return depth > 0 ? max(step, 1.0f) : min(step, -1.0f);
    }

    Internal::KeyReader Internal::ReadKeys(const Element* element)
    {
        const auto& focus = g_Context->Nav.Current().Focus;
        const u32 keys = (1u << (u8)EventKind::Text) | (1u << (u8)EventKind::Key);
        if (!element || !element->Behavior.KeyboardFocusable || focus.TargetID != element->ID
            || !(g_Context->Input.UnconsumedEventMask & keys)) return {};
        const bool active = focus.State == KeyboardFocusState::Active;
        return { .Target = element, .Hot = !active, .AcceptsText = active && element->Behavior.AcceptsText, .TabCaptured = focus.TabCaptured };
    }

    static bool ReadCommand(const Event& event, bool tabCaptured, KeyboardOp* op)
    {
        const auto action = event.Action;
        const auto command = Input::Internal::GetCommand(action);
        if (command.Navigate.Valid)
        {
            op->Kind = KeyboardOpKind::Navigate;
            op->Navigate = command.Navigate;
            op->Navigate.KeepMark = (event.Modifiers & ::Input::Modifier::Shift) != 0;
        }
        else if (command.Edit.Valid)
        {
            op->Kind = KeyboardOpKind::Edit;
            op->Edit = command.Edit;
        }
        else if (action == Input::Builtins::Accept) op->Kind = KeyboardOpKind::Submit;
        else if (action == Input::Builtins::Cancel) op->Kind = KeyboardOpKind::Cancel;
        else if (Internal::IsSpacePress(event)) op->Kind = KeyboardOpKind::Space;
        else if (tabCaptured && (action == Input::Builtins::FocusNext || action == Input::Builtins::FocusPrevious))
        {
            op->Kind = KeyboardOpKind::Tab;
            op->TabDirection = action == Input::Builtins::FocusNext ? 1 : -1;
        }
        else return false;
        op->Modifiers = event.Modifiers;
        return true;
    }

    static Event* ReadText(Event* first, KeyboardOp* op)
    {
        Event* last = first;
        u32 capacity = 1;
        for (Event* evt = first; evt; evt = evt->Next)
        {
            if (evt->Action && (evt->Action != Input::Builtins::Activate || Internal::IsSpacePress(*evt))) break;
            if (evt->Kind != EventKind::Text) continue;
            capacity += evt->CodePoint >= 0x10000 ? 2 : 1;
            last = evt;
        }
        op->Kind = KeyboardOpKind::Text;
        op->Text = SString_MakeEmpty(GetArena(), capacity);
        for (Event* evt = first; evt != last->Next; evt = evt->Next)
        {
            if (evt->Kind != EventKind::Text || !evt->CodePoint) continue;
            SChar units[2];
            const u32 count = SChar_EncodeUtf16(evt->CodePoint, units);
            SStringInternal::AppendCounted(op->Text, units, count);
        }
        return last;
    }

    bool Internal::NextKey(KeyReader* reader, KeyboardOp* op)
    {
        if (!reader->Target) return false;
        for (Event* evt = reader->Last; NextEvent(&evt);)
        {
            *op = {};
            reader->First = reader->Last = evt;
            if (evt->Action)
            {
                reader->DeclinedSpace = IsSpacePress(*evt) ? evt : nullptr;
                if (ReadCommand(*evt, reader->TabCaptured, op)) return true;
            }
            else if (reader->AcceptsText && evt->Kind == EventKind::Text && evt->CodePoint)
            {
                reader->Last = ReadText(evt, op);
                return true;
            }
            else if (reader->AcceptsText && evt->IsTextKey()) ConsumeEvent(evt);
        }
        return false;
    }

    void Internal::TakeKey(KeyReader* reader, const KeyboardOp& op)
    {
        if (op.Kind == KeyboardOpKind::Navigate && reader->Hot) SetInputModality(InputModality::Keyboard);
        if (op.Kind == KeyboardOpKind::Text && reader->DeclinedSpace && SpaceText(reader->DeclinedSpace) == reader->First)
            ConsumeEvent(reader->DeclinedSpace);
        if (op.Kind == KeyboardOpKind::Space)
            if (Event* text = SpaceText(reader->First)) reader->Last = text;
        reader->DeclinedSpace = nullptr;

        Event* const last = reader->Last;
        for (Event* evt = reader->First;; evt = evt->Next)
        {
            if (evt->Kind == EventKind::Text || evt->Action || evt->IsTextKey()) ConsumeEvent(evt);
            if (evt == last) break;
        }
    }

    Element* Internal::FocusedElement(const ElementResult& result)
    {
        if (!result.Box || result.KeyboardFocus == KeyboardFocusState::None) return nullptr;
        Element* focused = GetElement(GetKeyboardFocus().TargetID);
        for (const Element* p = focused; p; p = VisualParentOf(p))
            if (p == result.Box) return focused;
        return nullptr;
    }

    ElementResult ResultFromElement(Element* element)
    {
        auto* ctx = g_Context;
        auto& input = ctx->Input;
        ElementResult result = {};
        result.Box = element;
        if (!element) return result;

        if (const auto* drag = FindDrag(input, element->ID))
        {
            if (drag->Started) result.Flags |= DragStarted;
            if (drag->Ended()) result.Flags |= DragEnded;
        }
        if (element->State.IsDropTarget) result.Flags |= DropHovering;
        if (ctx->Drop.DroppedID.IsValid() && ctx->Drop.DroppedID == element->ID) result.Flags |= Dropped;

        const auto& elFlags = element->Behavior;
        if (!Internal::IsPointerTarget(element) && !elFlags.KeyboardFocusable)
        {
            element->State.KeyboardFocus = KeyboardFocusState::None;
            if (element->Internal.Visible && !input.HoverSuppressed && Internal::HitTest(element, input.Position) && IsHoverInputAllowed(element))
                result.Flags |= MouseOver;
            return result;
        }

        const bool isClickable = elFlags.MouseClickable;
        const bool activates = !elFlags.Disabled;
        i8 hoverAllowedCache = -1;
        auto hoverAllowed = [&]() -> bool
        {
            if (hoverAllowedCache < 0) hoverAllowedCache = IsHoverInputAllowed(element) ? 1 : 0;
            return hoverAllowedCache != 0;
        };

        const auto& focus = ctx->Nav.Current().Focus;
        KeyboardFocusState keyboardFocus =
            (elFlags.KeyboardFocusable && focus.TargetID == element->ID) ? focus.State : KeyboardFocusState::None;

        if (isClickable || element->Internal.Scrollable || keyboardFocus != KeyboardFocusState::None)
        {
            u32 wanted = (1u << (u8)EventKind::InputReset);
            if (isClickable) wanted |= (1u << (u8)EventKind::PointerDown) | (1u << (u8)EventKind::PointerUp);
            if (element->Internal.Scrollable) wanted |= (1u << (u8)EventKind::Scroll);
            if ((input.UnconsumedEventMask & wanted) != 0)
                ProcessPointerAndScrollEvents(input, element, result, activates, hoverAllowedCache);
            else
                result.Modifiers |= input.FrameModifiers;

            Event* boundary = ctx->Nav.Boundary;
            if (activates && keyboardFocus == KeyboardFocusState::Hot && !elFlags.KeyboardActivatable && boundary
                && boundary->KeyPhase == ::Input::KeyPhase::Press
                && (boundary->Action == Input::Builtins::Accept || boundary->Action == Input::Builtins::Activate))
            {
                SetInputModality(InputModality::Keyboard);
                result.Flags |= KeyboardPressed;
                ConsumeEvent(boundary);
            }
        }

        if (isClickable && activates)
        {
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
            {
                if (input.ActiveID[k] != element->ID) continue;
                if (k == 0 && input.Drag.State == DragPhase::Pressed && input.Drag.SourceID == element->ID) continue;
                result.Flags |= (LeftDragging << k);
                if (MultiPress(input, k, element->ID, 2)) result.Flags |= (LeftDoubleDragging << k);
                if (MultiPress(input, k, element->ID, 3)) result.Flags |= (LeftTripleDragging << k);
            }
        }

        if (!input.HoverSuppressed && Internal::HitTest(element, input.Position) && hoverAllowed())
        {
            result.Flags |= MouseOver;
            if ((isClickable || elFlags.Hoverable) && (!input.RoutingValid || input.HoverTarget == element)
                && (!input.HotID.IsValid() || input.HotID == element->ID))
            {
                bool noOtherCapture = true;
                for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                    if (input.ActiveID[k].IsValid() && input.ActiveID[k] != element->ID) { noOtherCapture = false; break; }
                if (noOtherCapture)
                {
                    input.HotID = element->ID;
                    ctx->FrameCursor = element->Style.Cursor;
                    result.Flags |= Hovering;
                }
            }
        }

        if (result.Flags & LeftPressed) keyboardFocus = Internal::FocusOnPress(element);

        auto& st = element->State;
        st.KeyboardFocus = result.KeyboardFocus = keyboardFocus;
        st.IsHot = (input.HotID == element->ID);
        st.IsActive = (input.ActiveID[0] == element->ID) && activates;

        const f32 hotTarget = (st.IsHot && !st.IsActive && st.KeyboardFocus != KeyboardFocusState::Active) ? 1.0f : 0.0f;
        const f32 activeTarget = st.IsActive ? 1.0f : 0.0f;
        const f32 focusTarget = (st.KeyboardFocus != KeyboardFocusState::None && input.Modality == InputModality::Keyboard) ? 1.0f : 0.0f;
        st.HotSettling = Animation::Approach(st.HotT, hotTarget, ctx->AnimRate);
        st.ActiveSettling = Animation::Approach(st.ActiveT, activeTarget, ctx->AnimRate);
        st.FocusSettling = Animation::Approach(st.FocusT, focusTarget, ctx->AnimRate);
        return result;
    }

    void Internal::PushEvent(const ::Input::Event& evt)
    {
        Event uiEvt = {};
        static_cast<::Input::Event&>(uiEvt) = evt;
        PushEvent(uiEvt);
    }

    void Internal::PushEvent(const Event& evt)
    {
        auto* ctx = g_Context;
        auto& input = ctx->Input;
        Event* e = SArena_PushCopy<Event>(ctx->FrameContext->Arena, &evt, 1);
        e->Next = e->Prev = nullptr;

        const f32 scale = ctx->FrameContext->Scale;
        if (evt.Kind == EventKind::MouseMove)
        {
            input.HoverSuppressed = false;
            input.Position = { (i32)(evt.Position.X / scale), (i32)(evt.Position.Y / scale) };
            e->Position = input.Position;
        }
        else if (evt.Kind == EventKind::DropEnter || evt.Kind == EventKind::DropMove || evt.Kind == EventKind::Drop)
        {
            e->Position = { (i32)(evt.Position.X / scale), (i32)(evt.Position.Y / scale) };
        }
        else if (evt.Kind == EventKind::TouchDown || evt.Kind == EventKind::TouchMove
                 || evt.Kind == EventKind::TouchUp || evt.Kind == EventKind::TouchCancel)
        {
            input.HoverSuppressed = true;
            e->Position = { (i32)(evt.Position.X / scale), (i32)(evt.Position.Y / scale) };
        }
        else if (evt.Kind == EventKind::Scroll || evt.Kind == EventKind::Magnify
                 || ((evt.Kind == EventKind::PointerDown || evt.Kind == EventKind::PointerUp) && evt.PointerButton != ::Input::PointerButton::None))
        {
            if (evt.Kind == EventKind::PointerDown) input.HoverSuppressed = false;
            e->Position = input.Position;
        }

        if (evt.DropPayload)
        {
            if (ctx->Drop.FrameDropCount < DropContext::MAX_FRAME_DROPS) ctx->Drop.FrameDrops[ctx->Drop.FrameDropCount++] = evt.DropPayload;
            else { ::Input::Internal::Drop::Release(evt.DropPayload); e->DropPayload = nullptr; }
        }
        if (evt.Kind == EventKind::InputReset) ResetPointer(input);
        TrackMouseButtonEdge(*e);
        LinkEvent(e, nullptr);
        input.UnconsumedEventMask |= (1u << (u8)e->Kind);
        input.FrameModifiers |= e->Modifiers;
    }

    static_assert((u8)::Input::PointerButton::Left == 1 && (u8)::Input::PointerButton::Middle == 2 && (u8)::Input::PointerButton::Right == 3
        && MiddlePressed == (LeftPressed << 1) && RightPressed == (LeftPressed << 2)
        && MiddleDragging == (LeftDragging << 1) && RightDragging == (LeftDragging << 2)
        && MiddleDoubleDragging == (LeftDoubleDragging << 1) && RightDoubleDragging == (LeftDoubleDragging << 2)
        && MiddleTripleDragging == (LeftTripleDragging << 1) && RightTripleDragging == (LeftTripleDragging << 2)
        && MiddleReleased == (LeftReleased << 1) && RightReleased == (LeftReleased << 2)
        && MiddleClicked == (LeftClicked << 1) && RightClicked == (LeftClicked << 2)
        && MiddleDoubleClicked == (LeftDoubleClicked << 1) && RightDoubleClicked == (LeftDoubleClicked << 2)
        && MiddleTripleClicked == (LeftTripleClicked << 1) && RightTripleClicked == (LeftTripleClicked << 2));

    bool NextEvent(Event** evt)
    {
        Event* cur = *evt ? (*evt)->Next : g_Context->Input.Events.First;
        *evt = cur;
        return cur != nullptr;
    }

    void ConsumeEvent(Event* evt)
    {
        if (!evt) return;
        if (g_Context->Nav.Boundary == evt) g_Context->Nav.Boundary = nullptr;
        Internal::EventQueue& q = g_Context->Input.Events;
        S_FAIL_IF(evt->Prev == evt);
        S_FAIL_IF(q.Count == 0);
        if (evt->Prev) evt->Prev->Next = evt->Next;
        else q.First = evt->Next;
        if (evt->Next) evt->Next->Prev = evt->Prev;
        else q.Last = evt->Prev;
        q.Count--;
        evt->Prev = evt;
    }

    bool Internal::ConsumeActionEvent(Input::ActionHandle handle)
    {
        bool fired = false;
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Action != handle) continue;
            if (fired)
            {
                DeferKeyboardAfter(evt->Prev);
                break;
            }
            ConsumeEvent(evt);
            fired = true;
        }
        return fired;
    }

    bool CancelPressed() { return g_Context->Nav.CancelPressed; }

    Point32 GetMousePosition() { return g_Context->Input.Position; }
    Point32 GetMousePositionInScrollSpace(const Element* el) { return TransformPoint(g_Context->Input.Position, el->Geometry.CumulativeScrollTransform); }
    ElementID GetHotID() { return g_Context->Input.HotID; }

    ElementID Internal::PointerOrigin(::Input::PointerButton button)
    {
        if (const ElementID active = GetActiveID(button); active.IsValid()) return active;
        const ElementID clicked = ClickedElement(button);
        return clicked.IsValid() ? clicked : g_Context->Input.PressTargetID;
    }

    ElementID Internal::ClickedElement(::Input::PointerButton button)
    {
        S_FAIL_IF(!IsMouseButton(button));
        const auto& input = g_Context->Input;
        const u8 index = MouseButtonIndex(button);
        return input.Mouse[index].Clicked ? input.PressIDHistory[index][0] : ElementID{};
    }

    ElementID GetActiveID(::Input::PointerButton button) { return IsMouseButton(button) ? g_Context->Input.ActiveID[MouseButtonIndex(button)] : ElementID{}; }
    bool IsMouseButtonDown(::Input::PointerButton button) { return IsMouseButton(button) && g_Context->Input.Mouse[MouseButtonIndex(button)].Down; }

    f32 ScrollPixelsFromDelta(f32 delta, ::Input::ScrollUnit unit)
    {
        constexpr u16 c_wheelLinePixelsDesign = 60;
        return unit == ::Input::ScrollUnit::Line ? delta * (f32)Sp(c_wheelLinePixelsDesign) : delta;
    }

    void ReportScrollEnds(Element* el, bool atTop, bool atBottom, bool atLeft, bool atRight)
    {
        if (!el) return;
        el->ScrollEnds = (u8)((atTop ? ScrollAtTop : 0) | (atBottom ? ScrollAtBottom : 0)
                           | (atLeft ? ScrollAtLeft : 0) | (atRight ? ScrollAtRight : 0));
    }

    ScrollAxes ScrollableAxes(const Element* el)
    {
        if (!el || !el->Internal.Scrollable) return ScrollAxes::None;
        ScrollAxes axes = ScrollAxes::None;
        if (el->Geometry.OverflowSize.Width > 0) axes = axes | ScrollAxes::Horizontal;
        if (el->Geometry.OverflowSize.Height > 0) axes = axes | ScrollAxes::Vertical;
        return axes;
    }

    WheelDelta ResolveWheelDelta(const Event& event, ScrollAxes available)
    {
        if (available == ScrollAxes::None) return {};
        const f32 x = ScrollPixelsFromDelta(event.ScrollDeltaX, event.ScrollUnit);
        const f32 y = ScrollPixelsFromDelta(event.ScrollDeltaY, event.ScrollUnit);
        const bool h = HasAxis(available, ScrollAxes::Horizontal);
        const bool v = HasAxis(available, ScrollAxes::Vertical);
        if (h && !v) return { x != 0.0f ? x : y, 0.0f };
        if (!h) return { 0.0f, y };
        if (x == 0.0f && (event.Modifiers & ::Input::Modifier::Shift) != 0) return { y, 0.0f };
        return { x, y };
    }

    void CancelDrag(ElementID id)
    {
        if (!id.IsValid() || !g_Context || g_Context->Input.Drag.SourceID != id) return;
        auto& input = g_Context->Input;
        auto& drag = input.Drag;
        if (!drag.Held()) return;
        if (Event* down = drag.PressEvent; down && down->Prev != down) ConsumeEvent(down);
        input.PressIDHistory[0][0] = {};
        if (drag.State == DragPhase::Pressed) drag = { .Earlier = drag.Earlier };
        else drag.State = DragPhase::Cancelled;
        if (input.ActiveID[0] == id) input.ActiveID[0] = {};
        if (input.HotID == id) input.HotID = {};
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    DropState GetDropState()
    {
        const auto& d = g_Context->Drop;
        return { d.Active, d.Position, d.Summary, d.TargetID };
    }

    const ::Input::DropPayload* GetDropPayload(ElementID id)
    {
        return id.IsValid() && g_Context->Drop.DroppedID == id ? g_Context->Drop.Payload : nullptr;
    }

    DragState GetDragState(ElementID id)
    {
        const auto* drag = FindDrag(g_Context->Input, id);
        if (!drag) return {};
        return {
            .DragID = drag->State == DragPhase::Dragging ? drag->SourceID : ElementID{},
            .DragStartValue = drag->StartValue,
            .SourceID = drag->SourceID,
            .PressPosition = drag->PressPosition,
            .Position = drag->Position,
            .Samples = drag->Samples,
            .Started = drag->Started,
            .Released = drag->State == DragPhase::Released,
            .Cancelled = drag->State == DragPhase::Cancelled,
        };
    }

    void SetDragStartValue(ElementID id, f32 value)
    {
        if (id.IsValid() && g_Context->Input.Drag.SourceID == id) g_Context->Input.Drag.StartValue = value;
    }

    bool IsKeyboardModality() { return g_Context && g_Context->Input.Modality == InputModality::Keyboard; }
}
