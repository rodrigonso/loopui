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
        using Internal::KeyboardNavState;
        using Internal::DropContext;
        using Internal::InputModality;
        using Internal::ScrollChildren;
        using Internal::g_Context;
        using Internal::LiveID;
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

        Element* ResolveParentKeyboardNavRoot(Element* element)
        {
            if (!element || element->State.ParentKeyboardNavRootID == 0) return nullptr;
            auto& memo = g_Context->Nav.RootMemo;
            const u64 id = element->State.ParentKeyboardNavRootID;
            if (id == memo.ID) return memo.Root;
            Element* root = SSparseSet_Find(&g_Context->ElementPool, id);
            if (root) memo = { id, root };
            return root;
        }

        S_FORCEINLINE bool TakeRootNavAction(Input::ActionHandle action, bool requireUnmodified = true)
        {
            constexpr u16 c_blocking = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->Action != action) continue;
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
                if (evt->Kind == EventKind::Action && evt->Action == action) return true;
            return false;
        }

        S_FORCEINLINE bool IsKeyboardNavCandidate(Element* el, Element* scope)
        {
            return el != scope && el->Behavior.KeyboardFocusable && el->State.LastFrameUsed + 1 >= GetCurrentFrame();
        }

        S_FORCEINLINE bool IsNestedKeyboardNavRoot(Element* el, Element* scope) { return el != scope && el->Behavior.IsOpaqueKeyboardNavRoot(); }

        Element* FindFirstKeyboardFocusCandidate(Element* root)
        {
            for (Element* child = FirstChildOf(root); child; child = NextSiblingOf(child))
            {
                if (IsKeyboardNavCandidate(child, root)) return child;
                if (child->Behavior.IsOpaqueKeyboardNavRoot()) continue;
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
            if (!input.RoutingValid) return element->State.FloatingRootID == 0;
            for (u8 button = 0; button < PointerState::MOUSE_BUTTON_COUNT; button++)
            {
                const ElementID id = input.ActiveID[button];
                if (!id.IsValid()) continue;
                if (Element* active = SSparseSet_Find(&g_Context->ElementPool, id.Value))
                    if (element->State.FloatingRootID == active->State.FloatingRootID) return true;
            }
            const Element* hover = input.HoverTarget;
            return element->State.FloatingRootID == (hover ? hover->State.FloatingRootID : 0);
        }

        using Internal::PointerTargets;
        using Internal::FindPointerTargets;
        using Internal::CanElementScrollAxis;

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

        Element* ChainScrollTarget(const PointerTargets& targets, const Event& evt)
        {
            if (!targets.Scroll) return nullptr;
            const u64 floating = targets.Hover ? targets.Hover->State.FloatingRootID : 0;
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
            if (id == 0) return nullptr;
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
                if (allowLatch) latch.Active = target ? target->ID : 0;
                return target;
            }
            case GesturePhase::Changed:
            {
                latch.Handoff = 0;
                latch.InMomentum = false;
                Element* target = ActiveGestureTarget(latch.Active, requireScrollable);
                if (!target) { target = resolve(); if (allowLatch) latch.Active = target ? target->ID : 0; }
                return target;
            }
            case GesturePhase::Momentum:
            {
                latch.InMomentum = true;
                Element* target = ActiveGestureTarget(latch.Active, requireScrollable);
                if (!target && latch.Handoff != 0)
                {
                    target = ActiveGestureTarget(latch.Handoff, requireScrollable);
                    if (target) latch.Active = target->ID;
                }
                latch.Handoff = 0;
                if (!target) { target = resolve(); if (allowLatch) latch.Active = target ? target->ID : 0; }
                return target;
            }
            case GesturePhase::Ended:
            {
                Element* target = ActiveGestureTarget(latch.Active, requireScrollable);
                if (!target) target = endFallback();
                latch.Handoff = latch.InMomentum ? ElementID(0) : latch.Active;
                latch.Active = 0;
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

        void RoutePointerInput()
        {
            auto* ctx = g_Context;
            auto& input = ctx->Input;
            input.RoutingValid = false;
            input.HoverTarget = nullptr;
            input.PressTargetID = input.ScrollTargetID = 0;
            if (!ctx->RootElement) return;

            input.RoutingValid = true;
            Point32 resolvedAt = input.Position;
            PointerTargets targets = FindPointerTargets(resolvedAt);
            input.HoverTarget = targets.Hover;
            input.PressTargetID = targets.Press ? targets.Press->ID : 0;
            input.ScrollTargetID = targets.Scroll ? targets.Scroll->ID : 0;

            auto targetsAt = [&](Point32 pos) -> const PointerTargets&
            {
                if (pos.X != resolvedAt.X || pos.Y != resolvedAt.Y) { resolvedAt = pos; targets = FindPointerTargets(pos); }
                return targets;
            };

            ElementID routedActive[PointerState::MOUSE_BUTTON_COUNT];
            memcpy(routedActive, input.ActiveID, sizeof(routedActive));

            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind == EventKind::InputReset) { memset(routedActive, 0, sizeof(routedActive)); input.ResetGestures(); continue; }
                if (evt->Kind == EventKind::Scroll)
                {
                    const bool hasDelta = evt->ScrollDeltaX != 0.0f || evt->ScrollDeltaY != 0.0f;
                    Element* target = RouteGesture(input.ScrollGesture, evt->GesturePhase, true, hasDelta,
                        [&]() { return ChainScrollTarget(targetsAt(evt->Position), *evt); },
                        [&]() { return targetsAt(evt->Position).Scroll; });
                    evt->TargetID = target ? target->ID : 0;
                    continue;
                }
                if (evt->Kind == EventKind::Magnify)
                {
                    auto resolveMagnify = [&]() { const PointerTargets& hit = targetsAt(evt->Position); return hit.Scroll ? hit.Scroll : hit.Hover; };
                    Element* target = RouteGesture(input.MagnifyGesture, evt->GesturePhase, false, true, resolveMagnify, resolveMagnify);
                    evt->TargetID = target ? target->ID : 0;
                    continue;
                }
                if (!IsMouseButton(evt->PointerButton) || (evt->Kind != EventKind::PointerDown && evt->Kind != EventKind::PointerUp)) continue;
                if (evt->Kind == EventKind::PointerDown) { SetInputModality(InputModality::Pointer); input.ResetGestures(); }

                const u8 btnIdx = MouseButtonIndex(evt->PointerButton);
                if (evt->Kind == EventKind::PointerUp && routedActive[btnIdx] != 0)
                {
                    evt->TargetID = routedActive[btnIdx];
                    routedActive[btnIdx] = 0;
                    continue;
                }
                Element* target = targetsAt(evt->Position).Press;
                evt->TargetID = target ? target->ID : 0;
                if (evt->Kind == EventKind::PointerDown) routedActive[btnIdx] = evt->TargetID;
            }
        }

        bool EligibleDragSource(const Element* src)
        {
            return src && src->Behavior.Draggable && src->Behavior.MouseClickable && !src->Behavior.Disabled
                   && src->State.LastFrameUsed + 1 >= g_Context->CurrentFrame;
        }

        void ResolveDragInput()
        {
            auto& input = g_Context->Input;
            auto& drag = input.Drag;
            if (drag.DragID.IsValid() && !EligibleDragSource(GetElement(drag.SourceID))) CancelDrag(drag.SourceID);

            DragSample* last = nullptr;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (!drag.SourceID.IsValid() && evt->Kind == EventKind::PointerDown && evt->PointerButton == ::Input::PointerButton::Left
                    && EligibleDragSource(GetElement(evt->TargetID)))
                {
                    drag.SourceID = drag.DragID = evt->TargetID;
                    drag.PressPosition = drag.Position = evt->Position;
                    drag.Started = true;
                    input.ActiveID[0] = drag.SourceID;
                }
                if (!drag.DragID.IsValid()) continue;

                if (evt->Kind == EventKind::MouseMove || (evt->Kind == EventKind::PointerUp && evt->PointerButton == ::Input::PointerButton::Left))
                {
                    auto* sample = SArena_PushAndZeroStruct(GetArena(), DragSample);
                    sample->Position = drag.Position = evt->Position;
                    if (last) last->Next = sample;
                    else drag.Samples = sample;
                    last = sample;
                    if (evt->Kind == EventKind::PointerUp) { drag.Released = true; drag.DragID = 0; }
                }
                if (evt->Kind == EventKind::InputReset || (evt->Kind == EventKind::Action && evt->Semantics.Kind == Input::Semantic::Cancel))
                {
                    drag.Cancelled = true;
                    drag.DragID = 0;
                }
            }
            if (drag.Cancelled) CancelDrag(drag.SourceID);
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

        ElementID EffectiveKeyboardNavRootID()
        {
            auto* ctx = g_Context;
            const auto& nav = ctx->Nav;
            if (nav.RootExplicitlyChanged || nav.PreviousRootID == 0) return nav.RootID;
            for (Element* cur = SSparseSet_Find(&ctx->ElementPool, nav.RootID.Value); cur; cur = ResolveParentKeyboardNavRoot(cur))
                if (cur->ID == nav.PreviousRootID) return nav.RootID;
            return nav.PreviousRootID;
        }

        void RegisterActiveNavRoot(u64 id)
        {
            auto& nav = g_Context->Nav;
            if (nav.ActiveRootsOverflowed) return;
            for (u32 i = 0; i < nav.ActiveRootCount; ++i)
                if (nav.ActiveRoots[i] == id) return;
            if (nav.ActiveRootCount < KeyboardNavState::MAX_ACTIVE_ROOTS) nav.ActiveRoots[nav.ActiveRootCount++] = id;
            else nav.ActiveRootsOverflowed = true;
        }

        void SetKeyboardFocusTarget(Element* root, ElementID targetID, KeyboardFocusState state)
        {
            if (!root) return;
            root->State.KeyboardFocusTargetID = targetID.Value;
            root->State.KeyboardFocusTargetState = state;
            root->State.KeyboardFocusInitialized = true;
            if (state != KeyboardFocusState::None) RegisterActiveNavRoot(root->ID.Value);
        }

        void ClearKeyboardFocusTarget(Element* root) { SetKeyboardFocusTarget(root, 0, KeyboardFocusState::None); }

        bool IsValidKeyboardFocusTarget(Element* root, Element* target, KeyboardFocusState state, bool requireCurrentFrame)
        {
            if (!root || !target || state == KeyboardFocusState::None || target->State.ParentKeyboardNavRootID != root->ID.Value) return false;
            if (requireCurrentFrame ? (target->State.LastFrameUsed != g_Context->CurrentFrame)
                                    : (target->State.LastFrameUsed + 1 < g_Context->CurrentFrame))
                return false;
            return state == KeyboardFocusState::Hot ? target->Behavior.KeyboardFocusable
                                                    : (target->Behavior.KeyboardActivatable || target->Behavior.IsKeyboardNavRoot());
        }

        i32 FindSuspendedFocus(u64 rootID)
        {
            const auto& nav = g_Context->Nav;
            for (u32 i = 0; i < nav.SuspendedFocusCount; ++i)
                if (nav.SuspendedFocuses[i].RootID == rootID) return (i32)i;
            return -1;
        }

        bool RestoreSuspendedKeyboardFocus(Element* root, bool requireCurrentFrame)
        {
            if (!root || !root->Behavior.IsOpaqueKeyboardNavRoot()) return false;
            auto& nav = g_Context->Nav;
            const i32 idx = FindSuspendedFocus(root->ID.Value);
            if (idx < 0) return false;
            const auto saved = nav.SuspendedFocuses[idx];
            nav.SuspendedFocuses[idx] = nav.SuspendedFocuses[--nav.SuspendedFocusCount];

            Element* parent = ResolveParentKeyboardNavRoot(root);
            if (!parent || parent->State.KeyboardFocusTargetID != root->ID.Value || parent->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
                return false;

            Element* target = SSparseSet_Find(&g_Context->ElementPool, saved.TargetID);
            if (IsValidKeyboardFocusTarget(parent, target, saved.State, requireCurrentFrame))
                SetKeyboardFocusTarget(parent, target->ID, saved.State);
            else
                ClearKeyboardFocusTarget(parent);

            bool activeChain = true;
            for (Element *c = parent, *p = ResolveParentKeyboardNavRoot(c); p; c = p, p = ResolveParentKeyboardNavRoot(c))
                if (p->State.KeyboardFocusTargetID != c->ID.Value || p->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
                {
                    activeChain = false;
                    break;
                }
            if (activeChain)
            {
                Element* leaf = parent;
                for (;;)
                {
                    Element* active = SSparseSet_Find(&g_Context->ElementPool, leaf->State.KeyboardFocusTargetID);
                    if (leaf->State.KeyboardFocusTargetState != KeyboardFocusState::Active || !active || !active->Behavior.IsKeyboardNavRoot()
                        || active->State.ParentKeyboardNavRootID != leaf->ID.Value)
                        break;
                    leaf = active;
                }
                nav.RootID = leaf->ID;
            }
            nav.RootExplicitlyChanged = true;
            return true;
        }

        void ActivateKeyboardNavRootChain(Element* root)
        {
            auto& nav = g_Context->Nav;
            for (Element *child = root, *parent = ResolveParentKeyboardNavRoot(child); parent;
                 child = parent, parent = ResolveParentKeyboardNavRoot(child))
            {
                if (child->Behavior.IsOpaqueKeyboardNavRoot()
                    && !(parent->State.KeyboardFocusTargetID == child->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active))
                {
                    const i32 existing = FindSuspendedFocus(child->ID.Value);
                    if (existing >= 0)
                    {
                        if (parent->State.KeyboardFocusTargetState != KeyboardFocusState::None)
                            nav.SuspendedFocuses[existing] = { child->ID.Value, parent->State.KeyboardFocusTargetID, parent->State.KeyboardFocusTargetState };
                    }
                    else if (nav.SuspendedFocusCount < KeyboardNavState::MAX_SUSPENDED_FOCUS)
                    {
                        nav.SuspendedFocuses[nav.SuspendedFocusCount++] = {
                            child->ID.Value, parent->State.KeyboardFocusTargetID, parent->State.KeyboardFocusTargetState
                        };
                    }
                }
                SetKeyboardFocusTarget(parent, child->ID, KeyboardFocusState::Active);
            }
            nav.RootID = root->ID;
            nav.RootExplicitlyChanged = true;
        }

        bool ApplyKeyboardFocus(Element* target, KeyboardFocusState state)
        {
            Element* root = ResolveParentKeyboardNavRoot(target);
            if (!IsValidKeyboardFocusTarget(root, target, state, false)) return false;
            SetKeyboardFocusTarget(root, target->ID, state);
            ActivateKeyboardNavRootChain(root);
            return true;
        }

        Element* FindDirectionalCandidate(Element* keyboardRoot, Element* focusBox, i32 dirX, i32 dirY)
        {
            const Rect32 curRect = WindowRect(focusBox, focusBox->Geometry.BorderRect);
            const i32 curCX = (curRect.Left + curRect.Right) / 2, curCY = (curRect.Top + curRect.Bottom) / 2;
            Element* scope = nullptr;
            for (Element* p = VisualParentOf(focusBox); p && p != keyboardRoot; p = VisualParentOf(p))
                if (p->Internal.Scrollable) { scope = p; break; }

            Element *best = nullptr, *bestInScope = nullptr;
            f32 bestScore = 1e18f, bestScopeScore = 1e18f;
            TraversePreOrder(keyboardRoot,
                [&](Element* el, u16) -> bool
                {
                    if (el == keyboardRoot) return true;
                    if (el == focusBox || !IsKeyboardNavCandidate(el, keyboardRoot)) return !el->Behavior.IsKeyboardNavRoot();

                    const Rect32 rect = WindowRect(el, el->Geometry.BorderRect);
                    const i32 dx = (rect.Left + rect.Right) / 2 - curCX, dy = (rect.Top + rect.Bottom) / 2 - curCY;
                    if (!((dirX > 0 && dx <= 0) || (dirX < 0 && dx >= 0) || (dirY > 0 && dy <= 0) || (dirY < 0 && dy >= 0)))
                    {
                        const f32 primary = dirX ? (f32)abs(dx) : (f32)abs(dy), cross = dirX ? (f32)abs(dy) : (f32)abs(dx);
                        const bool overlap = dirX ? !(rect.Bottom <= curRect.Top || rect.Top >= curRect.Bottom)
                                                  : !(rect.Right <= curRect.Left || rect.Left >= curRect.Right);
                        const f32 score = primary + (overlap ? 0.0f : cross * 4.0f);
                        if (score < bestScore) { bestScore = score; best = el; }
                        if (scope && score < bestScopeScore)
                            for (Element* p = VisualParentOf(el); p; p = VisualParentOf(p))
                                if (p == scope) { bestScopeScore = score; bestInScope = el; break; }
                    }
                    return !el->Behavior.IsKeyboardNavRoot();
                });
            return bestInScope ? bestInScope : best;
        }

        Element* FindInTabOrder(Element* tabScope, Element* searchStart, bool forward)
        {
            auto deepestLast = [tabScope](Element* box)
            {
                while (LastChildOf(box) && !IsNestedKeyboardNavRoot(box, tabScope)) box = LastChildOf(box);
                return box;
            };
            for (Element* box = searchStart;;)
            {
                Element* prev = box;
                if (forward)
                {
                    if (FirstChildOf(box) && !IsNestedKeyboardNavRoot(box, tabScope)) box = FirstChildOf(box);
                    else
                    {
                        for (Element* p = box; p && p != tabScope; p = VisualParentOf(p))
                        {
                            if (NextSiblingOf(p)) { box = NextSiblingOf(p); break; }
                            Element* vp = VisualParentOf(p);
                            if (vp == tabScope || !vp) { box = FirstChildOf(tabScope); break; }
                        }
                    }
                }
                else
                {
                    if (PrevSiblingOf(box)) box = deepestLast(PrevSiblingOf(box));
                    else { Element* vp = VisualParentOf(box); box = (vp && vp != tabScope) ? vp : deepestLast(tabScope); }
                }
                if (box == prev) return nullptr;
                if (box != searchStart && IsKeyboardNavCandidate(box, tabScope) && !box->Behavior.SkipTabOrder) return box;
                if (box == searchStart) return nullptr;
            }
        }

        bool MoveKeyboardFocus(Element* keyboardRoot, Element* focusBox)
        {
            bool next = false, prev = false;
            i32 dirX = 0, dirY = 0;
            if (TakeRootNavAction(Input::Builtins::FocusPrevious)) prev = true;
            else if (TakeRootNavAction(Input::Builtins::FocusNext)) next = true;
            if (keyboardRoot->Behavior.KeyboardNavRootX)
            {
                if (TakeRootNavAction(Input::Builtins::MoveCharacterNext)) { dirX = 1; next = true; }
                else if (TakeRootNavAction(Input::Builtins::MoveCharacterPrevious)) { dirX = -1; prev = true; }
            }
            if (keyboardRoot->Behavior.KeyboardNavRootY)
            {
                if (TakeRootNavAction(Input::Builtins::MoveDown)) { dirY = 1; next = true; }
                else if (TakeRootNavAction(Input::Builtins::MoveUp)) { dirY = -1; prev = true; }
            }
            if (!next && !prev) return false;

            const bool directional = (dirX != 0 || dirY != 0) && focusBox;
            Element* scope = keyboardRoot;
            if (!directional && keyboardRoot->Behavior.KeyboardNavRootTransparent)
                if (Element* parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot)) scope = parentRoot;
            Element* best = directional ? FindDirectionalCandidate(keyboardRoot, focusBox, dirX, dirY)
                                        : FindInTabOrder(scope, focusBox ? focusBox : scope, next);
            if (!best) return false;

            const KeyboardFocusState state = (!directional && best->Behavior.KeyboardActivatable && !best->Behavior.CaptureTab && !best->Behavior.IsKeyboardNavRoot())
                                                 ? KeyboardFocusState::Active
                                                 : KeyboardFocusState::Hot;
            if (!ApplyKeyboardFocus(best, state)) return false;
            ScrollIntoView(best->ID);
            return true;
        }

        void HandleKeyboardNavCancel(Element* keyboardRoot)
        {
            Element* parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot);
            const auto entered = [](const Element* parent, const Element* root)
            {
                return parent && parent->State.KeyboardFocusTargetID == root->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
            };
            bool passedThrough = false;
            while (keyboardRoot->Behavior.KeyboardNavRootTransparent && !keyboardRoot->Behavior.KeyboardFocusable && entered(parentRoot, keyboardRoot))
            {
                keyboardRoot = parentRoot;
                parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot);
                passedThrough = true;
            }
            if (entered(parentRoot, keyboardRoot))
            {
                if (keyboardRoot->Behavior.KeyboardNavRootHoldsCancel || !TakeRootNavAction(Input::Builtins::Cancel)) return;
                if (!keyboardRoot->Behavior.KeyboardNavRootTransparent)
                {
                    g_Context->Nav.CancelledRootID = keyboardRoot->ID;
                    ExitKeyboardNavRoot(keyboardRoot->ID);
                }
                else SetKeyboardFocusTarget(parentRoot, keyboardRoot->ID, KeyboardFocusState::Hot);
            }
            else if ((passedThrough || keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Hot) && TakeRootNavAction(Input::Builtins::Cancel))
            {
                ClearKeyboardFocusTarget(keyboardRoot);
            }
        }

        void ProcessKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            if (ctx->Nav.RootID == 0) return;
            Element* keyboardRoot = SSparseSet_Find(&ctx->ElementPool, ctx->Nav.RootID.Value);
            if (!keyboardRoot) return;

            if (!keyboardRoot->State.KeyboardFocusInitialized)
            {
                keyboardRoot->State.KeyboardFocusInitialized = true;
                if (keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::None)
                    if (Element* first = FindFirstKeyboardFocusCandidate(keyboardRoot)) ApplyKeyboardFocus(first, KeyboardFocusState::Hot);
            }

            Element* focusBox = SSparseSet_Find(&ctx->ElementPool, keyboardRoot->State.KeyboardFocusTargetID);

            bool restoreActiveFocus = false;
            if (keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Active && focusBox && !focusBox->Behavior.IsKeyboardNavRoot())
            {
                if (TakeRootNavAction(Input::Builtins::ReleaseKeyboardCapture, false))
                {
                    keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Hot;
                    return;
                }
                const bool cancelled = HasRootNavAction(Input::Builtins::Cancel);
                restoreActiveFocus = !cancelled && !focusBox->Behavior.CaptureTab
                                     && (HasRootNavAction(Input::Builtins::FocusNext) || HasRootNavAction(Input::Builtins::FocusPrevious));
                if (!cancelled && !restoreActiveFocus) return;
                SetInputModality(InputModality::Keyboard);
                keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Hot;
                if (cancelled) return;
            }

            if (keyboardRoot->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
            {
                Input::ActionHandle activation = {};
                if (focusBox && !restoreActiveFocus)
                {
                    for (Event* evt = nullptr; NextEvent(&evt);)
                        if (evt->Kind == EventKind::Action && evt->KeyPhase == ::Input::KeyPhase::Press
                            && (evt->Action == Input::Builtins::Accept || evt->Action == Input::Builtins::Activate))
                        {
                            activation = evt->Action;
                            break;
                        }
                }
                if (activation && focusBox->Behavior.IsKeyboardNavRoot())
                {
                    TakeRootNavAction(activation, false);
                    ActivateKeyboardNavRootChain(focusBox);
                    if (focusBox->State.KeyboardFocusTargetState == KeyboardFocusState::None)
                    {
                        focusBox->State.KeyboardFocusInitialized = false;
                        if (Element* first = FindFirstKeyboardFocusCandidate(focusBox)) ApplyKeyboardFocus(first, KeyboardFocusState::Hot);
                    }
                }
                else if (activation && focusBox->Behavior.KeyboardActivatable)
                {
                    TakeRootNavAction(activation, false);
                    keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Active;
                }
                else if (MoveKeyboardFocus(keyboardRoot, focusBox))
                {
                    restoreActiveFocus = false;
                }
            }

            if (restoreActiveFocus) keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Active;
            if (keyboardRoot->State.KeyboardFocusTargetState != KeyboardFocusState::Active) HandleKeyboardNavCancel(keyboardRoot);
        }

        void ResolveKeyEvents()
        {
            const bool textFocusActive = GetKeyboardFocus().State == KeyboardFocusState::Active;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (Input::Internal::IsCapturing())
                {
                    if (evt->Kind == EventKind::Key)
                    {
                        if (evt->KeyPhase == ::Input::KeyPhase::Press) Input::Internal::ApplyCapture(evt->Key, evt->Modifiers, evt->KeyPhase);
                        ConsumeEvent(evt);
                    }
                    else if (evt->Kind == EventKind::Text) ConsumeEvent(evt);
                    continue;
                }
                if (evt->Kind != EventKind::Key || evt->KeyPhase == ::Input::KeyPhase::Release) continue;
                const Input::ActionHandle action = Input::Internal::ResolveAction(evt->Key, evt->Modifiers, evt->KeyPhase);
                if (!action.IsValid()) continue;
                const Input::ActionScope scope = Input::GetScope(action);
                if (scope == Input::ActionScope::Global && evt->IsText && textFocusActive) continue;
                evt->Kind = EventKind::Action;
                evt->Action = action;
                evt->ActionScope = scope;
                evt->Semantics = Input::GetSemantics(action);
            }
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
                        if (active == element->ID) active = 0;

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
                        input.ActiveID[btnIdx] = 0;
                        if (!inBounds) input.HotID = 0;
                        if (activates)
                        {
                            result.Flags |= (LeftReleased << btnIdx);
                            if (inBounds)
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
                    && evt->KeyPhase == ::Input::KeyPhase::Press && evt->Kind == EventKind::Action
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

        S_NOINLINE void ProcessKeyboardResultEvents(ElementResult& result, KeyboardFocusState keyboardFocus, bool activates)
        {
            const bool keyboardActive = keyboardFocus == KeyboardFocusState::Active;
            u32 textCapacity = 0;
            for (Event* evt = nullptr; NextEvent(&evt);)
                if (keyboardActive && evt->Kind == EventKind::Text && evt->CodePoint != 0) textCapacity += evt->CodePoint >= 0x10000 ? 2 : 1;

            SString textRun = textCapacity > 0 ? SString_MakeEmpty(GetArena(), textCapacity + 1) : SString{};
            // An element takes one keyboard operation a frame (a run of typed text counts as one);
            // later events are held back in order for the next frame so fast bursts never reorder.
            bool tookOperation = false, tookText = false, deferring = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (keyboardActive && evt->Kind == EventKind::Key && evt->IsText)
                {
                    if (deferring) Internal::DeferEvent(evt);
                    else ConsumeEvent(evt);
                    continue;
                }
                if (keyboardActive && evt->Kind == EventKind::Text && evt->CodePoint != 0)
                {
                    if (deferring || (tookOperation && !tookText)) { deferring = true; Internal::DeferEvent(evt); continue; }
                    SChar units[2];
                    const u32 unitCount = SChar_EncodeUtf16(evt->CodePoint, units);
                    SStringInternal::AppendCounted(textRun, units, unitCount);
                    tookOperation = tookText = true;
                    ConsumeEvent(evt);
                    continue;
                }
                if (evt->Kind != EventKind::Action || evt->ActionScope != Input::ActionScope::ActiveElement) continue;

                const auto& sem = evt->Semantics;
                const bool navigates = keyboardActive && sem.Kind == Input::Semantic::Navigate;
                const bool edits = keyboardActive && sem.Kind == Input::Semantic::Edit;
                const bool submits = keyboardActive && activates && sem.Kind == Input::Semantic::Accept;
                const bool cancels = sem.Kind == Input::Semantic::Cancel;
                if (!navigates && !edits && !submits && !cancels) continue;

                if (deferring || tookOperation) { deferring = true; Internal::DeferEvent(evt); continue; }
                tookOperation = true;

                if (navigates) result.Navigate = { true, sem.DeltaUnit, sem.DeltaX, sem.DeltaY, (evt->Modifiers & ::Input::Modifier::Shift) != 0 };
                else if (edits) result.Edit = { true, sem.Op, sem.DeltaUnit, sem.DeltaX };
                else if (submits) { result.Submitted = true; result.SubmitModifiers = evt->Modifiers; }
                else result.Cancelled = true;
                ConsumeEvent(evt);
            }
            result.Text = textRun;
        }
    }

    namespace Internal
    {
        void DeferEvent(Event* evt)
        {
            auto& input = g_Context->Input;
            if (input.DeferredEventCount < PointerState::MAX_DEFERRED_EVENTS) input.DeferredEvents[input.DeferredEventCount++] = *evt;
            ConsumeEvent(evt);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void InitInput(SArena* permanentArena)
        {
            g_Context->Input.Touch = CreateTouchState(permanentArena);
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
            const u32 deferredCount = input.DeferredEventCount;
            input.DeferredEventCount = 0;
            for (u32 i = 0; i < deferredCount; i++) PushEvent(input.DeferredEvents[i]);

            input.HotID = 0;
            ctx->FrameCursor = Cursor::Arrow;
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                if (input.ActiveID[k] != 0 && !input.Mouse[k].Down) input.ActiveID[k] = 0;
            for (PointerState::MouseEdges& edges : input.Mouse) edges.Pressed = false;

            if (input.Drag.Released || input.Drag.Cancelled) input.Drag = {};
            input.Drag.Started = false;
            input.Drag.Samples = nullptr;
            for (u32 i = 0; i < drop.FrameDropCount; ++i) ::Input::Internal::Drop::Release(drop.FrameDrops[i]);
            drop.FrameDropCount = 0;
            drop.Payload = nullptr;
            drop.DroppedID = 0;

            input.RoutingValid = false;
            input.HoverTarget = nullptr;
            input.PressTargetID = input.ScrollTargetID = 0;
            input.UnconsumedEventMask = 0;
            input.FrameModifiers = 0;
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
                    if (inAppBarControl && el->State.FloatingRootID == el->ID.Value && VisualParentOf(el) == root && (b.MouseClickable || b.Hoverable))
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

        bool CanElementScrollAxis(const Element* el, f32 dx, f32 dy, bool* outCanX, bool* outCanY)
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
            Event* e = SArena_PushStruct(ctx->FrameContext->Arena, Event);
            *e = evt;
            e->Next = e->Prev = nullptr;
            if (e->Kind == EventKind::MouseMove) ctx->Input.Position = e->Position;
            TrackMouseButtonEdge(*e);
            LinkEvent(e, before);
        }

        void BeginBuildInput()
        {
            auto* ctx = g_Context;
            auto& input = ctx->Input;
            auto& nav = ctx->Nav;
            ResolveTouchEvents();
            ResolveKeyEvents();
            nav.CancelPressed = HasRootNavAction(Input::Builtins::Cancel);
            RoutePointerInput();
            ResolveDragInput();
            ResolveDropInput();
            nav.CancelledRootID = 0;
            ProcessKeyboardNavFocus();
            input.UnconsumedEventMask = 0;
            input.FrameModifiers = 0;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                input.UnconsumedEventMask |= (1u << (u8)evt->Kind);
                input.FrameModifiers |= evt->Modifiers;
            }
            nav.PreviousRootID = nav.RootID;
            nav.RootID = 0;
            nav.RootExplicitlyChanged = false;
        }

        void SyncElementInput(Element* element)
        {
            auto* ctx = g_Context;
            const auto& flags = element->Behavior;
            element->State.IsDropTarget = ctx->Drop.Active && ctx->Drop.TargetID == element->ID
                && flags.Droppable && !flags.Disabled && (flags.DropKinds & ctx->Drop.Summary.Kinds) != 0;

            if (ctx->Input.Drag.SourceID == element->ID && (!flags.Draggable || !flags.MouseClickable || flags.Disabled))
            {
                ctx->Input.Drag.Cancelled = true;
                CancelDrag(element->ID);
            }

            if (!element->Hierarchy.Parent)
            {
                if (flags.IsKeyboardNavRoot()) ctx->Nav.RootID = element->ID;
                return;
            }

            Element* owningRoot = ResolveParentKeyboardNavRoot(element);
            if (owningRoot && owningRoot->State.KeyboardFocusTargetID == element->ID.Value)
            {
                const KeyboardFocusState state = owningRoot->State.KeyboardFocusTargetState;
                const bool valid = (state == KeyboardFocusState::Hot && flags.KeyboardFocusable)
                                   || (state == KeyboardFocusState::Active && (flags.KeyboardActivatable || flags.IsKeyboardNavRoot()));
                if (!valid && !RestoreSuspendedKeyboardFocus(element, false)) ClearKeyboardFocusTarget(owningRoot);
            }
            if (flags.IsKeyboardNavRoot()
                && (!owningRoot
                    || (owningRoot->ID == ctx->Nav.RootID && owningRoot->State.KeyboardFocusTargetID == element->ID.Value
                        && owningRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Active)))
            {
                ctx->Nav.RootID = element->ID;
            }
        }

        void FinishBuildInput()
        {
            auto* ctx = g_Context;
            Element* target = nullptr;
            bool resolved = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->KeyPhase == ::Input::KeyPhase::Release) continue;
                const Input::ActionHandle a = evt->Action;
                const bool page = a == Input::Builtins::MovePageUp || a == Input::Builtins::MovePageDown || a == Input::Builtins::Activate;
                const bool edge = a == Input::Builtins::MoveDocumentStart || a == Input::Builtins::MoveDocumentEnd || a == Input::Builtins::MoveLineStart || a == Input::Builtins::MoveLineEnd;
                const bool line = a == Input::Builtins::MoveUp || a == Input::Builtins::MoveDown;
                const bool sideways = a == Input::Builtins::MoveCharacterPrevious || a == Input::Builtins::MoveCharacterNext;
                if (!page && !edge && !line && !sideways) continue;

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
                const bool back = a == Input::Builtins::MovePageUp || a == Input::Builtins::MoveDocumentStart || a == Input::Builtins::MoveLineStart || a == Input::Builtins::MoveUp || a == Input::Builtins::MoveCharacterPrevious;
                f32 x = target->Scroll.TargetX, y = target->Scroll.TargetY;
                if (page) y += (back ? -1.0f : 1.0f) * max(view * 0.875f, step);
                else if (edge) y = back ? 0.0f : (f32)target->Geometry.OverflowSize.Height;
                else if (line) y += back ? -step : step;
                else x += back ? -step : step;
                ScrollTo(target->ID, { (i32)x, (i32)y });
                ConsumeEvent(evt);
            }

            if (ctx->Input.Mouse[0].Pressed && ctx->Input.ActiveID[0] == 0)
            {
                Element* root = SSparseSet_Find(&ctx->ElementPool, ctx->Nav.RootID.Value);
                if (!root) root = ctx->RootElement;
                if (root && root->Behavior.IsKeyboardNavRoot()) ClearKeyboardFocusTarget(root);
            }
        }

        void UpdatePostLayoutDrop()
        {
            if (g_Context->Drop.Active && UpdateDropTarget(true) != g_Context->Drop.TargetID)
                UI::RequestNextFrame(UI::FrameReason::Input);
        }

        Element* ResolveKeyboardFocusOverlayTarget()
        {
            if (g_Context->Input.Modality != InputModality::Keyboard) return nullptr;
            Element* root = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value);
            if (!root || !root->Behavior.IsKeyboardNavRoot()) return nullptr;
            Element* target = SSparseSet_Find(&g_Context->ElementPool, root->State.KeyboardFocusTargetID);
            return IsValidKeyboardFocusTarget(root, target, root->State.KeyboardFocusTargetState, false) ? target : nullptr;
        }

        void PruneKeyboardNavFocus()
        {
            auto checkRoot = [](Element& el)
            {
                if (!el.Behavior.IsKeyboardNavRoot() || el.State.KeyboardFocusTargetState == KeyboardFocusState::None) return false;
                Element* target = SSparseSet_Find(&g_Context->ElementPool, el.State.KeyboardFocusTargetID);
                if (!IsValidKeyboardFocusTarget(&el, target, el.State.KeyboardFocusTargetState, true))
                {
                    if (!target || !RestoreSuspendedKeyboardFocus(target, true)) ClearKeyboardFocusTarget(&el);
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
                return el.State.KeyboardFocusTargetState != KeyboardFocusState::None;
            };

            Context* ctx = g_Context;
            auto& nav = ctx->Nav;
            if (!nav.ActiveRootsOverflowed)
            {
                u32 kept = 0;
                for (u32 i = 0; i < nav.ActiveRootCount; ++i)
                {
                    Element* el = SSparseSet_Find(&ctx->ElementPool, nav.ActiveRoots[i]);
                    if (el && checkRoot(*el)) nav.ActiveRoots[kept++] = nav.ActiveRoots[i];
                }
                nav.ActiveRootCount = kept;
                return;
            }

            nav.ActiveRootCount = 0;
            nav.ActiveRootsOverflowed = false;
            SSparseSet_ForEach(&ctx->ElementPool, [&](u64 id, Element& el) { if (checkRoot(el)) RegisterActiveNavRoot(id); });
        }

        void RetireElementInput(ElementID id)
        {
            auto& nav = g_Context->Nav;
            auto& input = g_Context->Input;
            const i32 idx = FindSuspendedFocus(id.Value);
            if (idx >= 0) nav.SuspendedFocuses[idx] = nav.SuspendedFocuses[--nav.SuspendedFocusCount];
            if (input.Drag.DragID == id) CancelDrag(id);
            if (input.HotID == id) input.HotID = 0;
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                if (input.ActiveID[k] == id) input.ActiveID[k] = 0;
        }
    }

    ElementResult ResultFromElement(Element* element)
    {
        auto* ctx = g_Context;
        auto& input = ctx->Input;
        ElementResult result = {};
        result.Box = element;
        if (!element) return result;

        if (input.Drag.SourceID == element->ID)
        {
            if (!EligibleDragSource(element)) { input.Drag.Cancelled = true; CancelDrag(element->ID); }
            if (input.Drag.Started) result.Flags |= DragStarted;
            if (input.Drag.Released || input.Drag.Cancelled) result.Flags |= DragEnded;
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
            const Point32 passiveMouse = TransformPoint(input.Position, elGeo.CumulativeScrollTransform);
            if (!input.HoverSuppressed && PointInRect(passiveMouse, elGeo.BorderRect) && PointInRect(passiveMouse, elGeo.ClipRect) && IsHoverInputAllowed(element))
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

        KeyboardFocusState keyboardFocus = KeyboardFocusState::None;
        if (elFlags.KeyboardFocusable || elFlags.IsKeyboardNavRoot())
        {
            if (Element* navRoot = ResolveParentKeyboardNavRoot(element))
                if (navRoot->ID == EffectiveKeyboardNavRootID() && navRoot->State.KeyboardFocusTargetID == element->ID.Value)
                    keyboardFocus = navRoot->State.KeyboardFocusTargetState;
        }

        if (isClickable || element->Internal.Scrollable || keyboardFocus != KeyboardFocusState::None)
        {
            u32 wanted = (1u << (u8)EventKind::InputReset);
            if (isClickable) wanted |= (1u << (u8)EventKind::PointerDown) | (1u << (u8)EventKind::PointerUp);
            if (element->Internal.Scrollable) wanted |= (1u << (u8)EventKind::Scroll);
            if (activates && !elFlags.KeyboardActivatable && keyboardFocus == KeyboardFocusState::Hot)
                wanted |= (1u << (u8)EventKind::Action);

            if ((input.UnconsumedEventMask & wanted) != 0)
                ProcessPointerAndScrollEvents(input, element, result, keyboardFocus, activates, hoverAllowedCache);
            else
                result.Modifiers |= input.FrameModifiers;

            if (keyboardFocus != KeyboardFocusState::None
                && (input.UnconsumedEventMask & ((1u << (u8)EventKind::Text) | (1u << (u8)EventKind::Key) | (1u << (u8)EventKind::Action))) != 0)
            {
                ProcessKeyboardResultEvents(result, keyboardFocus, activates);
            }
        }

        if (isClickable && activates)
        {
            for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
            {
                if (input.ActiveID[k] != element->ID) continue;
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
                && (input.HotID == 0 || input.HotID == element->ID))
            {
                bool noOtherCapture = true;
                for (u8 k = 0; k < PointerState::MOUSE_BUTTON_COUNT; k++)
                    if (input.ActiveID[k] != 0 && input.ActiveID[k] != element->ID) { noOtherCapture = false; break; }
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

    void EnterKeyboardNavRoot(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (!root || !root->Behavior.IsKeyboardNavRoot()) return;
        Element* parent = ResolveParentKeyboardNavRoot(root);
        if (!parent) return;
        const bool wasActive = parent->State.KeyboardFocusTargetID == root->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
        ActivateKeyboardNavRootChain(root);
        if (!wasActive && root->State.KeyboardFocusTargetState == KeyboardFocusState::None) root->State.KeyboardFocusInitialized = false;
    }

    void ExitKeyboardNavRoot(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (root && root->Behavior.IsOpaqueKeyboardNavRoot()) RestoreSuspendedKeyboardFocus(root, false);
    }

    bool IsKeyboardNavRootActive(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (!root || !root->Behavior.IsKeyboardNavRoot()) return false;
        Element* parent = ResolveParentKeyboardNavRoot(root);
        return parent && parent->State.KeyboardFocusTargetID == navRootID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
    }

    KeyboardFocusInfo GetKeyboardFocus()
    {
        Element* root = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value);
        if (!root || !root->Behavior.IsKeyboardNavRoot()) return {};
        return { LiveID(root->State.KeyboardFocusTargetID), root->State.KeyboardFocusTargetState };
    }

    bool IsInActiveKeyboardNavRoot(const Element* element) { return GetActiveKeyboardNavRootDistance(element) >= 0; }

    i32 GetActiveKeyboardNavRootDistance(const Element* element)
    {
        if (!element) return -1;
        Element* navRoot = element->Behavior.IsKeyboardNavRoot() ? const_cast<Element*>(element)
                                                                 : ResolveParentKeyboardNavRoot(const_cast<Element*>(element));
        if (!navRoot) return -1;
        i32 distance = 0;
        for (Element* active = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value); active;
             active = ResolveParentKeyboardNavRoot(active), ++distance)
        {
            if (active->ID == navRoot->ID) return distance;
            if (active->Behavior.IsOpaqueKeyboardNavRoot()) return -1;
        }
        return -1;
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
        Event* e = SArena_PushStruct(ctx->FrameContext->Arena, Event);
        *e = evt;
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
        if (evt.Kind == EventKind::InputReset) input.ResetPointer();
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
            if (evt->Kind != EventKind::Action || evt->Action != handle) continue;
            if (!fired) { ConsumeEvent(evt); fired = true; }
            else DeferEvent(evt);
        }
        return fired;
    }

    bool CancelPressed() { return g_Context->Nav.CancelPressed; }

    Input::NavigateInfo NavigateFromEvent(const Event& evt)
    {
        if (evt.Kind != EventKind::Action || evt.Semantics.Kind != Input::Semantic::Navigate) return {};
        return { true, evt.Semantics.DeltaUnit, evt.Semantics.DeltaX, evt.Semantics.DeltaY, (evt.Modifiers & ::Input::Modifier::Shift) != 0 };
    }

    Point32 GetMousePosition() { return g_Context->Input.Position; }
    Point32 GetMousePositionInScrollSpace(const Element* el) { return TransformPoint(g_Context->Input.Position, el->Geometry.CumulativeScrollTransform); }
    ElementID GetHotID() { return LiveID(g_Context->Input.HotID); }
    ElementID GetActiveID(::Input::PointerButton button) { return IsMouseButton(button) ? LiveID(g_Context->Input.ActiveID[MouseButtonIndex(button)]) : ElementID{}; }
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
        if (!drag.Released) drag.Cancelled = true;
        drag.DragID = 0;
        if (input.ActiveID[0] == id) input.ActiveID[0] = 0;
        if (input.HotID == id) input.HotID = 0;
        for (Event* e = nullptr; NextEvent(&e);)
            if (e->TargetID == id && e->PointerButton == ::Input::PointerButton::Left && (e->Kind == EventKind::PointerDown || e->Kind == EventKind::PointerUp))
                ConsumeEvent(e);
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    DropState GetDropState()
    {
        const auto& d = g_Context->Drop;
        return { d.Active, d.Position, d.Summary, LiveID(d.TargetID) };
    }

    const ::Input::DropPayload* GetDropPayload(ElementID id)
    {
        return id.IsValid() && g_Context->Drop.DroppedID == id ? g_Context->Drop.Payload : nullptr;
    }

    DragState GetDragState(ElementID id)
    {
        const auto& d = g_Context->Input.Drag;
        return !id.IsValid() || d.SourceID == id ? d : DragState{};
    }

    void SetDragStartValue(ElementID id, f32 value)
    {
        if (id.IsValid() && g_Context->Input.Drag.SourceID == id) g_Context->Input.Drag.DragStartValue = value;
    }

    bool IsKeyboardModality() { return g_Context && g_Context->Input.Modality == InputModality::Keyboard; }
    bool WasKeyboardNavRootCancelled(ElementID id) { return g_Context && id.IsValid() && g_Context->Nav.CancelledRootID == id; }
}
