#include "loopui/pch.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/settings.h"
#include "loopui/platform/input/drop_internal.h"
#include <cmath>

namespace UI
{
    namespace
    {
        using Internal::Context;
        using Internal::PointerState;
        using Internal::PointerDrag;
        using DragPhase = PointerDrag::Phase;
        using Internal::KeyboardNavState;
        using Internal::DropContext;
        using Internal::InputModality;
        using Internal::ScrollChildren;
        using Internal::g_Context;
        using Internal::DefersScrollExemptChildren;
        using Internal::ForEachChildInPaintOrder;
        using Internal::WindowRect;
        using Internal::HitRect;

        S_FORCEINLINE bool IsMouseButton(::Input::PointerButton b)
        {
            return b >= ::Input::PointerButton::Left && b <= ::Input::PointerButton::Right;
        }

        S_FORCEINLINE u8 MouseButtonIndex(::Input::PointerButton b)
        {
            return (u8)b - (u8)::Input::PointerButton::Left;
        }

        void SetInputModality(InputModality modality)
        {
            if (g_Context->Input.Modality == modality) return;
            g_Context->Input.Modality = modality;
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        S_FORCEINLINE bool TakeRootNavAction(Input::ActionHandle action, bool requireUnmodified = true)
        {
            constexpr u16 c_blocking = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Action != action) continue;
                if (requireUnmodified && (evt->Modifiers & c_blocking) != 0) continue;
                SetInputModality(InputModality::Keyboard);
                ConsumeEvent(evt);
                return true;
            }
            return false;
        }

        S_FORCEINLINE bool HasRootNavAction(Input::ActionHandle action)
        {
            for (Event* evt = nullptr; NextEvent(&evt);)
                if (evt->Action == action) return true;
            return false;
        }

        S_FORCEINLINE bool IsKeyboardNavCandidate(const Element* el, const Element* scope)
        {
            return el != scope && el->Behavior.KeyboardFocusable && el->State.LastFrameUsed + 1 >= GetCurrentFrame();
        }

        S_FORCEINLINE bool IsNestedFocusScope(const Element* el, const Element* scope) { return el != scope && el->Behavior.FocusScope; }

        Element* FindFirstKeyboardFocusCandidate(Element* root)
        {
            for (Element* child = FirstChildOf(root); child; child = NextSiblingOf(child))
            {
                if (IsKeyboardNavCandidate(child, root)) return child;
                if (child->Behavior.FocusScope) continue;
                if (Element* d = FindFirstKeyboardFocusCandidate(child)) return d;
            }
            return nullptr;
        }

        template <typename Func> bool TraverseHitOrder(Element* root, Point32 position, Func&& visitor, u16 depth = 0)
        {
            if (!root) return true;
            const bool insideChildren = !root->Internal.ClipChildren
                || PointInRect(position, WindowRect(root, RectIntersection(root->Geometry.PaddingRect, root->Geometry.ClipRect)));
            if (insideChildren)
            {
                auto descend = [&](Element* child) { return TraverseHitOrder(child, position, visitor, (u16)(depth + 1)); };
                if (DefersScrollExemptChildren(root))
                {
                    if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::Exempt, descend)) return false;
                    if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::Scrolled, descend)) return false;
                }
                else if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::All, descend)) return false;
            }
            return visitor(root, depth);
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
                [&](Element* el, u16)
                {
                    const auto& b = el->Behavior;
                    if (el == root) return true;
                    const bool interactive = b.MouseClickable || b.Hoverable || b.Draggable || b.Droppable || el->Internal.Scrollable;
                    if (!interactive && !b.TouchActionNone) return true;
                    if (!PointInRect(position, HitRect(el))) return true;
                    if (inAppBarControl && el->State.FloatingRootID == el->ID && VisualParentOf(el) == root && (b.MouseClickable || b.Hoverable))
                        return true;
                    if (b.TouchActionNone && !targets.Hover) targets.TouchActionNone = true;
                    if (!interactive) return true;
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

        bool CanElementScrollAxis(const Element* el, f32 dx, f32 dy, bool* outCanX = nullptr, bool* outCanY = nullptr)
        {
            bool canX = false, canY = false;
            if (el && el->Internal.Scrollable)
            {
                if (el->OwnsScroll)
                {
                    canX = (dx < 0.0f && el->Scroll.TargetX > 0.0f) || (dx > 0.0f && el->Scroll.TargetX < (f32)el->Geometry.OverflowSize.Width);
                    canY = (dy < 0.0f && el->Scroll.TargetY > 0.0f) || (dy > 0.0f && el->Scroll.TargetY < (f32)el->Geometry.OverflowSize.Height);
                }
                else
                {
                    canY = dy != 0.0f && !(el->ScrollEnds & (dy < 0.0f ? 1 : 2));
                    canX = dx != 0.0f && !(el->ScrollEnds & (dx < 0.0f ? 4 : 8));
                }
            }
            if (outCanX) *outCanX = canX;
            if (outCanY) *outCanY = canY;
            return canX || canY;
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
                f32 dx = evt.ScrollDeltaX, dy = evt.ScrollDeltaY;
                if (el->OwnsScroll)
                {
                    const WheelDelta d = ResolveWheelDelta(evt, ScrollableAxes(el));
                    dx = d.X;
                    dy = d.Y;
                }
                if (CanElementScrollAxis(el, dx, dy)) return el;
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
                    if (release) drag = { .Earlier = drag.Earlier }; // Ordinary click.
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
                if (el->Behavior.Droppable && !el->Behavior.Disabled && (el->Behavior.DropKinds & offeredKinds) != 0 && PointInRect(position, HitRect(el)))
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

        Element* ActiveFocusScope()
        {
            auto* ctx = g_Context;
            if (ctx->Nav.ScopeCount > 0) return GetElement(ctx->Nav.Scopes[ctx->Nav.ScopeCount - 1].ScopeID);
            return ctx->RootElement;
        }

        bool IsDescendantOf(const Element* el, const Element* ancestor)
        {
            if (!el || !ancestor) return false;
            for (const Element* p = el; p; p = VisualParentOf(p))
                if (p == ancestor) return true;
            return false;
        }

        i32 FindFocusScope(ElementID id)
        {
            const auto& nav = g_Context->Nav;
            for (u32 i = 0; i < nav.ScopeCount; ++i)
                if (nav.Scopes[i].ScopeID == id) return (i32)i;
            return -1;
        }

        bool IsValidFocusTarget(const Element* target, KeyboardFocusState state, bool requireCurrentFrame)
        {
            if (!target || state == KeyboardFocusState::None) return false;
            if (requireCurrentFrame ? (target->State.LastFrameUsed != g_Context->CurrentFrame)
                                    : (target->State.LastFrameUsed + 1 < g_Context->CurrentFrame))
                return false;
            return state == KeyboardFocusState::Hot ? target->Behavior.KeyboardFocusable : target->Behavior.KeyboardActivatable;
        }

        bool ApplyKeyboardFocus(Element* target, KeyboardFocusState state)
        {
            auto& nav = g_Context->Nav;
            if (!IsValidFocusTarget(target, state, false)) return false;
            if (nav.ScopeCount > 0 && !IsDescendantOf(target, ActiveFocusScope())) return false;
            nav.FocusID = target->ID;
            nav.FocusState = state;
            if (nav.ScopeCount > 0) nav.Scopes[nav.ScopeCount - 1].Initialized = true;
            else nav.RootInitialized = true;
            return true;
        }

        Element* FindDirectionalCandidate(Element* arrowRoot, Element* focusBox, i32 dirX, i32 dirY)
        {
            const Rect32 curRect = WindowRect(focusBox, focusBox->Geometry.BorderRect);
            const i32 curCX = (curRect.Left + curRect.Right) / 2, curCY = (curRect.Top + curRect.Bottom) / 2;
            Element* scrollScope = nullptr;
            for (Element* p = VisualParentOf(focusBox); p && p != arrowRoot; p = VisualParentOf(p))
                if (p->Internal.Scrollable) { scrollScope = p; break; }

            Element *best = nullptr, *bestInScope = nullptr;
            f32 bestScore = 1e18f, bestScopeScore = 1e18f;
            TraversePreOrder(arrowRoot,
                [&](Element* el, u16) -> bool
                {
                    if (el == arrowRoot) return true;
                    const bool descend = el->Behavior.ArrowNav == 0 && !el->Behavior.FocusScope;
                    if (el == focusBox || !IsKeyboardNavCandidate(el, arrowRoot)) return descend;

                    const Rect32 rect = WindowRect(el, el->Geometry.BorderRect);
                    const i32 dx = (rect.Left + rect.Right) / 2 - curCX, dy = (rect.Top + rect.Bottom) / 2 - curCY;
                    if (!((dirX > 0 && dx <= 0) || (dirX < 0 && dx >= 0) || (dirY > 0 && dy <= 0) || (dirY < 0 && dy >= 0)))
                    {
                        const f32 primary = dirX ? (f32)abs(dx) : (f32)abs(dy), cross = dirX ? (f32)abs(dy) : (f32)abs(dx);
                        const bool overlap = dirX ? !(rect.Bottom <= curRect.Top || rect.Top >= curRect.Bottom)
                                                  : !(rect.Right <= curRect.Left || rect.Left >= curRect.Right);
                        const f32 score = primary + (overlap ? 0.0f : cross * 4.0f);
                        if (score < bestScore) { bestScore = score; best = el; }
                        if (scrollScope && score < bestScopeScore && IsDescendantOf(VisualParentOf(el), scrollScope))
                        {
                            bestScopeScore = score;
                            bestInScope = el;
                        }
                    }
                    return descend;
                });
            return bestInScope ? bestInScope : best;
        }

        Element* FindInTabOrder(Element* tabScope, Element* searchStart, bool forward)
        {
            auto deepestLast = [tabScope](Element* box)
            {
                while (LastChildOf(box) && !IsNestedFocusScope(box, tabScope)) box = LastChildOf(box);
                return box;
            };
            Element* start = searchStart;
            if (start == tabScope)
            {
                start = forward ? FirstChildOf(tabScope) : deepestLast(tabScope);
                if (!start || start == tabScope) return nullptr;
                if (IsKeyboardNavCandidate(start, tabScope) && !start->Behavior.SkipTabOrder) return start;
            }
            bool wrapped = false;
            for (Element* box = start;;)
            {
                Element* prev = box;
                if (forward)
                {
                    if (FirstChildOf(box) && !IsNestedFocusScope(box, tabScope)) box = FirstChildOf(box);
                    else
                    {
                        for (Element* p = box; p && p != tabScope; p = VisualParentOf(p))
                        {
                            if (NextSiblingOf(p)) { box = NextSiblingOf(p); break; }
                            Element* vp = VisualParentOf(p);
                            if (vp == tabScope || !vp)
                            {
                                if (wrapped) return nullptr;
                                wrapped = true;
                                box = FirstChildOf(tabScope);
                                break;
                            }
                        }
                    }
                }
                else
                {
                    if (PrevSiblingOf(box)) box = deepestLast(PrevSiblingOf(box));
                    else
                    {
                        Element* vp = VisualParentOf(box);
                        if (vp && vp != tabScope) box = vp;
                        else
                        {
                            if (wrapped) return nullptr;
                            wrapped = true;
                            box = deepestLast(tabScope);
                        }
                    }
                }
                if (!box || box == prev) return nullptr;
                if (box != start && IsKeyboardNavCandidate(box, tabScope) && !box->Behavior.SkipTabOrder) return box;
                if (box == start) return nullptr;
            }
        }

        bool MoveKeyboardFocus(Element* scope, Element* focusBox)
        {
            Element* arrowRoot = scope;
            if (focusBox)
            {
                for (Element* p = VisualParentOf(focusBox); p; p = VisualParentOf(p))
                {
                    if (p->Behavior.ArrowNav != 0 || p == scope) { arrowRoot = p; break; }
                }
            }

            bool next = false, prev = false;
            i32 dirX = 0, dirY = 0;
            if (TakeRootNavAction(Input::Builtins::FocusPrevious)) prev = true;
            else if (TakeRootNavAction(Input::Builtins::FocusNext)) next = true;
            if (arrowRoot->Behavior.HasArrowNav(ArrowNav::Horizontal))
            {
                if (TakeRootNavAction(Input::Builtins::MoveCharacterNext)) { dirX = 1; next = true; }
                else if (TakeRootNavAction(Input::Builtins::MoveCharacterPrevious)) { dirX = -1; prev = true; }
            }
            if (arrowRoot->Behavior.HasArrowNav(ArrowNav::Vertical))
            {
                if (TakeRootNavAction(Input::Builtins::MoveDown)) { dirY = 1; next = true; }
                else if (TakeRootNavAction(Input::Builtins::MoveUp)) { dirY = -1; prev = true; }
            }
            if (!next && !prev) return false;

            const bool directional = (dirX != 0 || dirY != 0) && focusBox;
            Element* best = directional ? FindDirectionalCandidate(arrowRoot, focusBox, dirX, dirY)
                                        : FindInTabOrder(scope, focusBox ? focusBox : scope, next);
            if (!best) return false;

            const KeyboardFocusState state =
                (!directional && best->Behavior.KeyboardActivatable && !best->Behavior.CaptureTab) ? KeyboardFocusState::Active : KeyboardFocusState::Hot;
            if (!ApplyKeyboardFocus(best, state)) return false;
            ScrollIntoView(best->ID);
            return true;
        }

        void HandleKeyboardNavCancel()
        {
            auto& nav = g_Context->Nav;
            if (nav.ScopeCount > 0)
            {
                const auto& top = nav.Scopes[nav.ScopeCount - 1];
                if (top.HoldsCancel || !TakeRootNavAction(Input::Builtins::Cancel)) return;
                nav.CancelledScopeID = top.ScopeID;
                PopFocusScope(nav.CancelledScopeID);
            }
            else if (nav.FocusState == KeyboardFocusState::Hot && TakeRootNavAction(Input::Builtins::Cancel))
            {
                ClearKeyboardFocus();
            }
        }

        void ProcessKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            auto& nav = ctx->Nav;
            Element* scope = ActiveFocusScope();
            if (!scope) return;

            const bool wasInitialized = nav.ScopeCount > 0 ? nav.Scopes[nav.ScopeCount - 1].Initialized != 0 : nav.RootInitialized != 0;
            if (!wasInitialized)
            {
                if (nav.ScopeCount > 0) nav.Scopes[nav.ScopeCount - 1].Initialized = true;
                else nav.RootInitialized = true;
                if (nav.FocusState == KeyboardFocusState::None)
                    if (Element* first = FindFirstKeyboardFocusCandidate(scope)) ApplyKeyboardFocus(first, KeyboardFocusState::Hot);
            }

            Element* focusBox = nav.FocusState != KeyboardFocusState::None ? GetElement(nav.FocusID) : nullptr;
            if (focusBox && !IsDescendantOf(focusBox, scope)) focusBox = nullptr;

            bool restoreActiveFocus = false;
            if (nav.FocusState == KeyboardFocusState::Active && focusBox)
            {
                if (TakeRootNavAction(Input::Builtins::ReleaseKeyboardCapture, false))
                {
                    nav.FocusState = KeyboardFocusState::Hot;
                    return;
                }
                const bool cancelled = HasRootNavAction(Input::Builtins::Cancel);
                restoreActiveFocus = !cancelled && !focusBox->Behavior.CaptureTab
                                     && (HasRootNavAction(Input::Builtins::FocusNext) || HasRootNavAction(Input::Builtins::FocusPrevious));
                if (!cancelled && !restoreActiveFocus) return;
                SetInputModality(InputModality::Keyboard);
                nav.FocusState = KeyboardFocusState::Hot;
                if (cancelled) return;
            }

            if (nav.FocusState != KeyboardFocusState::Active)
            {
                Input::ActionHandle activation = {};
                if (focusBox && !restoreActiveFocus && focusBox->Behavior.KeyboardActivatable)
                {
                    for (Event* evt = nullptr; NextEvent(&evt);)
                        if (evt->KeyPhase == ::Input::KeyPhase::Press
                            && (evt->Action == Input::Builtins::Accept || evt->Action == Input::Builtins::Activate))
                        {
                            activation = evt->Action;
                            break;
                        }
                }
                if (activation)
                {
                    TakeRootNavAction(activation, false);
                    nav.FocusState = KeyboardFocusState::Active;
                }
                else if (MoveKeyboardFocus(scope, focusBox))
                {
                    restoreActiveFocus = false;
                }
            }

            if (restoreActiveFocus) nav.FocusState = KeyboardFocusState::Active;
            if (nav.FocusState != KeyboardFocusState::Active) HandleKeyboardNavCancel();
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
            PointerState& input, Element* element, ElementResult& result, KeyboardFocusState keyboardFocus, bool activates, i8& hoverAllowedCache)
        {
            const auto& elFlags = element->Behavior;
            const auto& elGeo = element->Geometry;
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
                bool inBounds = false;
                if (needsGeometry)
                {
                    evtMouse = TransformPoint(evt->Position, elGeo.CumulativeScrollTransform);
                    inBounds = PointInRect(evtMouse, elGeo.BorderRect) && PointInRect(evtMouse, elGeo.ClipRect);
                }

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
                                if (MultiPress(input, btnIdx, element->ID, 2)) result.Flags |= (LeftDoubleClicked << btnIdx);
                                if (MultiPress(input, btnIdx, element->ID, 3)) result.Flags |= (LeftTripleClicked << btnIdx);
                            }
                        }
                        taken = true;
                    }
                }

                if (activates && !elFlags.KeyboardActivatable && keyboardFocus == KeyboardFocusState::Hot
                    && evt->KeyPhase == ::Input::KeyPhase::Press
                    && (evt->Action == Input::Builtins::Accept || evt->Action == Input::Builtins::Activate))
                {
                    SetInputModality(InputModality::Keyboard);
                    result.Flags |= KeyboardPressed;
                    taken = true;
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

        S_NOINLINE KeyboardOps ProcessKeyboardResultEvents(Element* element, KeyboardFocusState keyboardFocus, bool activates)
        {
            const bool keyboardActive = keyboardFocus == KeyboardFocusState::Active;
            const bool captureTab = keyboardActive && element->Behavior.CaptureTab;
            u32 capacity = 0;
            for (Event* evt = nullptr; NextEvent(&evt);)
                if (evt->Kind == EventKind::Text || evt->Action) capacity++;

            auto emitsSpace = [activates](const Event* e)
            {
                return activates && e->Action == Input::Builtins::Activate && e->KeyPhase == ::Input::KeyPhase::Press;
            };
            KeyboardOp* ops = capacity ? SArena_PushArray<KeyboardOp>(GetArena(), capacity) : nullptr;
            u32 count = 0;
            bool deferring = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                const auto action = evt->Action;
                if (keyboardActive && ((!action && evt->IsTextKey()) || (activates && action == Input::Builtins::Activate)))
                {
                    if (deferring) { Internal::DeferEvent(evt); continue; }
                    if (emitsSpace(evt))
                    {
                        KeyboardOp& op = ops[count++];
                        op.Kind = KeyboardOpKind::Space;
                        op.Modifiers = evt->Modifiers;
                    }
                    ConsumeEvent(evt);
                    continue;
                }
                const bool text = keyboardActive && evt->Kind == EventKind::Text && evt->CodePoint;
                if (!text && !action) continue;
                const auto command = Input::Internal::GetCommand(action);
                const bool navigate = keyboardActive && command.Navigate.Valid;
                const bool edit = command.Edit.Valid && (keyboardActive || (activates && keyboardFocus == KeyboardFocusState::Hot
                    && command.Edit.Op == Input::EditOp::Delete));
                const bool submit = keyboardActive && activates && action == Input::Builtins::Accept;
                const bool cancel = action == Input::Builtins::Cancel;
                const bool tab = captureTab && (action == Input::Builtins::FocusNext || action == Input::Builtins::FocusPrevious);
                if (!text && !navigate && !edit && !submit && !cancel && !tab) continue;

                const bool append = text && count > 0 && ops[count - 1].Kind == KeyboardOpKind::Text;
                const bool boundary = submit || cancel || tab;
                if (deferring || (count > 0 && !append && boundary))
                {
                    deferring = true;
                    Internal::DeferEvent(evt);
                    continue;
                }
                if (text)
                {
                    if (!append)
                    {
                        u32 textCap = 1;
                        for (Event* e = evt; e; e = e->Next)
                        {
                            if (emitsSpace(e) || (e->Action && Input::Internal::GetCommand(e->Action).IsEditing())) break;
                            if (e->Kind == EventKind::Text) textCap += e->CodePoint >= 0x10000 ? 2 : 1;
                        }
                        KeyboardOp& op = ops[count++];
                        op.Kind = KeyboardOpKind::Text;
                        op.Text = SString_MakeEmpty(GetArena(), textCap);
                    }
                    SChar units[2];
                    const u32 encoded = SChar_EncodeUtf16(evt->CodePoint, units);
                    SStringInternal::AppendCounted(ops[count - 1].Text, units, encoded);
                }
                else
                {
                    KeyboardOp& op = ops[count++];
                    op.Modifiers = evt->Modifiers;
                    if (navigate)
                    {
                        op.Kind = KeyboardOpKind::Navigate;
                        op.Navigate = command.Navigate;
                        op.Navigate.KeepMark = (evt->Modifiers & ::Input::Modifier::Shift) != 0;
                    }
                    else if (edit)
                    {
                        op.Kind = KeyboardOpKind::Edit;
                        op.Edit = command.Edit;
                    }
                    else if (submit) op.Kind = KeyboardOpKind::Submit;
                    else if (cancel) op.Kind = KeyboardOpKind::Cancel;
                    else
                    {
                        op.Kind = KeyboardOpKind::Tab;
                        op.TabDirection = action == Input::Builtins::FocusNext ? 1 : -1;
                    }
                    deferring = boundary;
                }
                ConsumeEvent(evt);
            }
            return { ops, count };
        }
    }

    namespace Internal
    {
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

                // 1:1 release velocity over 55ms, skipping trailing lift-off stalls (< 80 px/s in final 25ms).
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

        void DeferEvent(Event* evt)
        {
            Event deferred = *evt;
            deferred.Action = {};
            SArray_Push(&g_Context->Nav.DeferredEvents, deferred);
            ConsumeEvent(evt);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void InitInput(SArena* permanentArena)
        {
            g_Context->Nav.DeferredEvents = SArray_Make<Event>(permanentArena);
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
            auto& deferred = ctx->Nav.DeferredEvents;
            for (u32 i = 0; i < deferred.Count; i++) PushEvent(deferred.Data[i]);
            deferred.Count = 0;

            input.HotID = {};
            ctx->FrameCursor = Cursor::Arrow;
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                if (input.ActiveID[k].IsValid() && !input.Mouse[k].Down) input.ActiveID[k] = {};
            for (PointerState::MouseEdges& edges : input.Mouse) edges.Pressed = false;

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

        void ResolveKeyEvents()
        {
            const bool active = GetKeyboardFocus().State == KeyboardFocusState::Active;
            bool priorWork = false, defer = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Key && evt->Kind != EventKind::Text && evt->Kind != EventKind::InputReset) continue;
                if (defer && evt->Kind != EventKind::InputReset) { DeferEvent(evt); continue; }
                if (Input::Internal::CaptureEvent(*evt)) { ConsumeEvent(evt); continue; }
                if (evt->Kind == EventKind::Key && evt->KeyPhase != ::Input::KeyPhase::Release)
                {
                    const auto action = Input::Internal::ResolveAction(evt->Key, evt->Modifiers, evt->KeyPhase);
                    if (action && active && evt->IsTextKey() && Input::GetScope(action) == Input::ActionScope::Global) continue;
                    evt->Action = action;
                }
                if (!active) continue;
                const auto a = evt->Action;
                const bool boundary = a == Input::Builtins::FocusNext || a == Input::Builtins::FocusPrevious
                    || a == Input::Builtins::Cancel || a == Input::Builtins::ReleaseKeyboardCapture
                    || a == Input::Builtins::Accept;
                if (boundary)
                {
                    defer = true;
                    if (priorWork) DeferEvent(evt);
                }
                else if (evt->Kind == EventKind::Text
                    || (a && (Input::GetScope(a) == Input::ActionScope::ActiveElement || a == Input::Builtins::Activate)))
                {
                    priorWork = true;
                }
            }
        }

        void BeginBuildInput()
        {
            auto* ctx = g_Context;
            auto& input = ctx->Input;
            auto& nav = ctx->Nav;
            ResolveTouchEvents();
            nav.CancelPressed = HasRootNavAction(Input::Builtins::Cancel);
            RoutePointerInput();
            ResolveDropInput();
            nav.CancelledScopeID = {};
            nav.KeyboardInputTargetID = {};
            nav.CachedKeyboardInput = {};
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

        void FinishBuildInput()
        {
            auto* ctx = g_Context;
            Element* target = nullptr;
            bool resolved = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (!evt->Action) continue;
                auto move = Input::Internal::GetCommand(evt->Action).Navigate;
                if (evt->Action == Input::Builtins::Activate) move = { true, Input::Unit::Page, 0, 1 };
                if (!move.Valid || move.DeltaUnit == Input::Unit::Word) continue;
                const bool edge = move.DeltaUnit == Input::Unit::Line || move.DeltaUnit == Input::Unit::Document;
                if (!edge && (evt->Modifiers & ~::Input::Modifier::Shift)) continue;

                if (!resolved)
                {
                    const KeyboardFocusInfo focus = GetKeyboardFocus();
                    Element* start = focus.State != KeyboardFocusState::None ? GetElement(focus.TargetID) : GetElement(ctx->Input.ScrollTargetID);
                    if (!start) start = GetElement(ctx->Input.ScrollTargetID);
                    for (Element* el = start; el; el = VisualParentOf(el))
                        if (el->OwnsScroll && el->Internal.Scrollable) { target = el; break; }
                    resolved = true;
                }
                if (!target) break;

                const f32 view = (f32)(target->Geometry.ContentRect.Bottom - target->Geometry.ContentRect.Top);
                const f32 step = ScrollPixelsFromDelta(1.0f, ::Input::ScrollUnit::Line);
                f32 x = target->Scroll.TargetX, y = target->Scroll.TargetY;
                if (edge) y = move.DeltaX < 0 ? 0.0f : (f32)target->Geometry.OverflowSize.Height;
                else if (move.DeltaUnit == Input::Unit::Page) y += move.DeltaY * max(view * 0.875f, step);
                else { x += move.DeltaX * step; y += move.DeltaY * step; }
                ScrollTo(target->ID, { (i32)x, (i32)y });
                ConsumeEvent(evt);
            }

            if (ctx->Input.Mouse[0].Pressed && !ctx->Input.ActiveID[0].IsValid()) ClearKeyboardFocus();
        }

        void UpdatePostLayoutDrop()
        {
            if (g_Context->Drop.Active && UpdateDropTarget(true) != g_Context->Drop.TargetID)
                UI::RequestNextFrame(UI::FrameReason::Input);
        }

        Element* ResolveKeyboardFocusOverlayTarget()
        {
            auto* ctx = g_Context;
            if (ctx->Input.Modality != InputModality::Keyboard || ctx->Nav.FocusState == KeyboardFocusState::None) return nullptr;
            Element* target = GetElement(ctx->Nav.FocusID);
            return IsValidFocusTarget(target, ctx->Nav.FocusState, false) ? target : nullptr;
        }

        void PruneKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            auto& nav = ctx->Nav;
            for (u32 i = nav.ScopeCount; i-- > 0;)
            {
                Element* scopeEl = GetElement(nav.Scopes[i].ScopeID);
                if (!scopeEl || scopeEl->State.LastFrameUsed != ctx->CurrentFrame)
                {
                    PopFocusScope(nav.Scopes[i].ScopeID);
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }
            if (nav.FocusState != KeyboardFocusState::None)
            {
                Element* target = GetElement(nav.FocusID);
                if (!IsValidFocusTarget(target, nav.FocusState, true))
                {
                    ClearKeyboardFocus();
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }
        }

        void RetireElementInput(ElementID id)
        {
            auto& nav = g_Context->Nav;
            auto& input = g_Context->Input;
            if (nav.FocusID == id) ClearKeyboardFocus();
            if (FindFocusScope(id) >= 0) PopFocusScope(id);
            if (input.Drag.SourceID == id) CancelDrag(id);
            if (input.HotID == id) input.HotID = {};
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                if (input.ActiveID[k] == id) input.ActiveID[k] = {};
        }
    }

    KeyboardOps TakeKeyboardInput(Element* element)
    {
        if (!element || !element->Behavior.KeyboardFocusable) return {};
        auto& nav = g_Context->Nav;
        if (nav.FocusID != element->ID || nav.FocusState == KeyboardFocusState::None) return {};
        if (nav.KeyboardInputTargetID == element->ID) return nav.CachedKeyboardInput;

        KeyboardOps out = {};
        const u32 mask = (1u << (u8)EventKind::Text) | (1u << (u8)EventKind::Key);
        if ((g_Context->Input.UnconsumedEventMask & mask) != 0)
            out = ProcessKeyboardResultEvents(element, nav.FocusState, !element->Behavior.Disabled);

        nav.KeyboardInputTargetID = element->ID;
        nav.CachedKeyboardInput = out;
        return out;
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
        const auto& elGeo = element->Geometry;
        const bool anyInteractive = elFlags.MouseClickable || elFlags.Hoverable || elFlags.Draggable || elFlags.Droppable
                                    || elFlags.KeyboardFocusable || element->Internal.Scrollable;
        if (!anyInteractive)
        {
            element->State.KeyboardFocus = KeyboardFocusState::None;
            if (element->Internal.Visible && !input.HoverSuppressed)
            {
                const Point32 passiveMouse = TransformPoint(input.Position, elGeo.CumulativeScrollTransform);
                if (PointInRect(passiveMouse, elGeo.BorderRect) && PointInRect(passiveMouse, elGeo.ClipRect) && IsHoverInputAllowed(element))
                    result.Flags |= MouseOver;
            }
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

        KeyboardFocusState keyboardFocus =
            (elFlags.KeyboardFocusable && ctx->Nav.FocusID == element->ID) ? ctx->Nav.FocusState : KeyboardFocusState::None;

        if (isClickable || element->Internal.Scrollable || keyboardFocus != KeyboardFocusState::None)
        {
            u32 wanted = (1u << (u8)EventKind::InputReset);
            if (isClickable) wanted |= (1u << (u8)EventKind::PointerDown) | (1u << (u8)EventKind::PointerUp);
            if (element->Internal.Scrollable) wanted |= (1u << (u8)EventKind::Scroll);
            if (activates && !elFlags.KeyboardActivatable && keyboardFocus == KeyboardFocusState::Hot)
                wanted |= (1u << (u8)EventKind::Key);

            if ((input.UnconsumedEventMask & wanted) != 0)
                ProcessPointerAndScrollEvents(input, element, result, keyboardFocus, activates, hoverAllowedCache);
            else
                result.Modifiers |= input.FrameModifiers;

            if (keyboardFocus != KeyboardFocusState::None)
                result.Keyboard = TakeKeyboardInput(element);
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

        const Point32 mouse = TransformPoint(input.Position, elGeo.CumulativeScrollTransform);
        if (!input.HoverSuppressed && PointInRect(mouse, elGeo.BorderRect) && PointInRect(mouse, elGeo.ClipRect) && hoverAllowed())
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

        if (result.Flags & LeftPressed)
        {
            for (Element* c = element; c; c = VisualParentOf(c))
            {
                if (!c->Behavior.KeyboardFocusable) continue;
                const KeyboardFocusState state = c->Behavior.KeyboardActivatable ? KeyboardFocusState::Active : KeyboardFocusState::Hot;
                if (!ApplyKeyboardFocus(c, state)) continue;
                if (c == element) keyboardFocus = state;
                break;
            }
        }

        auto& st = element->State;
        st.KeyboardFocus = result.KeyboardFocus = keyboardFocus;
        st.IsHot = (input.HotID == element->ID);
        st.IsActive = (input.ActiveID[0] == element->ID) && activates;

        const f32 hotTarget = (st.IsHot && !st.IsActive && st.KeyboardFocus != KeyboardFocusState::Active) ? 1.0f : 0.0f;
        const f32 activeTarget = st.IsActive ? 1.0f : 0.0f;
        const f32 focusTarget = (st.KeyboardFocus != KeyboardFocusState::None && input.Modality == InputModality::Keyboard) ? 1.0f : 0.0f;
        const f32 rate = ctx->AnimRate;
        auto advance = [rate](f32& value, f32 target) -> bool
        {
            value += rate * (target - value);
            if (fabsf(value - target) <= 0.01f) { value = target; return false; }
            return true;
        };
        st.HotSettling = advance(st.HotT, hotTarget);
        st.ActiveSettling = advance(st.ActiveT, activeTarget);
        st.FocusSettling = advance(st.FocusT, focusTarget);
        return result;
    }

    bool SetKeyboardFocus(ElementID key, KeyboardFocusState state) { return ApplyKeyboardFocus(GetElement(key), state); }

    void ClearKeyboardFocus()
    {
        if (!g_Context) return;
        g_Context->Nav.FocusID = {};
        g_Context->Nav.FocusState = KeyboardFocusState::None;
    }

    KeyboardFocusInfo GetKeyboardFocus()
    {
        if (!g_Context || g_Context->Nav.FocusState == KeyboardFocusState::None) return {};
        return { g_Context->Nav.FocusID, g_Context->Nav.FocusState };
    }

    void PushFocusScope(ElementID scopeID, bool holdsCancel)
    {
        if (!g_Context || !scopeID.IsValid()) return;
        auto& nav = g_Context->Nav;
        const i32 existing = FindFocusScope(scopeID);
        if (existing >= 0)
        {
            nav.Scopes[existing].HoldsCancel = holdsCancel;
            return;
        }
        if (nav.ScopeCount >= KeyboardNavState::MAX_SCOPES) return;
        Element* scopeEl = GetElement(scopeID);
        const bool alreadyInside = scopeEl && nav.FocusState != KeyboardFocusState::None && IsDescendantOf(GetElement(nav.FocusID), scopeEl);
        nav.Scopes[nav.ScopeCount++] = {
            scopeID,
            alreadyInside ? ElementID{} : nav.FocusID,
            alreadyInside ? KeyboardFocusState::None : nav.FocusState,
            holdsCancel,
            alreadyInside,
        };
        if (!alreadyInside) ClearKeyboardFocus();
    }

    void PopFocusScope(ElementID scopeID)
    {
        if (!g_Context || !scopeID.IsValid()) return;
        auto& nav = g_Context->Nav;
        const i32 idx = FindFocusScope(scopeID);
        if (idx < 0) return;
        const auto popped = nav.Scopes[idx];
        const bool wasTop = (u32)idx == nav.ScopeCount - 1;
        if (!wasTop)
        {
            nav.Scopes[idx + 1].SavedFocusID = popped.SavedFocusID;
            nav.Scopes[idx + 1].SavedFocusState = popped.SavedFocusState;
            for (u32 i = (u32)idx; i + 1 < nav.ScopeCount; ++i) nav.Scopes[i] = nav.Scopes[i + 1];
            --nav.ScopeCount;
            return;
        }
        --nav.ScopeCount;
        Element* saved = GetElement(popped.SavedFocusID);
        if (IsValidFocusTarget(saved, popped.SavedFocusState, false)
            && (nav.ScopeCount == 0 || IsDescendantOf(saved, ActiveFocusScope())))
        {
            nav.FocusID = saved->ID;
            nav.FocusState = popped.SavedFocusState;
        }
        else ClearKeyboardFocus();
    }

    bool IsFocusScopeActive(ElementID scopeID) { return g_Context && scopeID.IsValid() && FindFocusScope(scopeID) >= 0; }

    bool WasFocusScopeCancelled(ElementID scopeID) { return g_Context && scopeID.IsValid() && g_Context->Nav.CancelledScopeID == scopeID; }

    bool IsInActiveFocusScope(const Element* element) { return g_Context && IsDescendantOf(element, ActiveFocusScope()); }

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
            if (!fired) { ConsumeEvent(evt); fired = true; }
            else DeferEvent(evt);
        }
        return fired;
    }

    bool CancelPressed() { return g_Context->Nav.CancelPressed; }

    Point32 GetMousePosition() { return g_Context->Input.Position; }
    Point32 GetMousePositionInScrollSpace(const Element* el) { return TransformPoint(g_Context->Input.Position, el->Geometry.CumulativeScrollTransform); }
    ElementID GetHotID() { return g_Context->Input.HotID; }
    ElementID GetActiveID(::Input::PointerButton button) { return IsMouseButton(button) ? g_Context->Input.ActiveID[MouseButtonIndex(button)] : ElementID{}; }
    bool IsMouseButtonDown(::Input::PointerButton button) { return IsMouseButton(button) && g_Context->Input.Mouse[MouseButtonIndex(button)].Down; }

    f32 ScrollPixelsFromDelta(f32 delta, ::Input::ScrollUnit unit)
    {
        constexpr u16 c_wheelLinePixelsDesign = 60;
        return unit == ::Input::ScrollUnit::Line ? delta * (f32)Sp(c_wheelLinePixelsDesign) : delta;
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
        // A cancellation before Build must not let the unprocessed down recapture the pointer.
        if (Event* down = drag.PressEvent; down && down->Prev != down) ConsumeEvent(down);
        else input.PressIDHistory[0][0] = {};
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
