#include "loopui/pch.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/input/actions_internal.h"

namespace UI
{
    namespace
    {
        using Internal::g_Context;
        using Internal::InputModality;
        using Internal::KeyboardNavState;
        using Internal::WindowRect;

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

        bool IsValidFocusTarget(const Element* target, bool requireCurrentFrame = false)
        {
            if (!target || !target->Behavior.KeyboardFocusable) return false;
            return GetCurrentFrame() - target->State.LastFrameUsed <= (requireCurrentFrame ? 0u : 1u);
        }

        bool IsKeyboardNavCandidate(const Element* el, const Element* scope)
        {
            if (el == scope || !IsValidFocusTarget(el)) return false;
            if (el->Internal.Visible) return true;
            // Offscreen scroll targets can be revealed; a collapsed, clipped subtree cannot.
            for (const Element* p = VisualParentOf(el); p; p = VisualParentOf(p))
            {
                if (p->Layout.Overflow != Overflow::Hidden) continue;
                const auto& rect = p->Geometry.BorderRect;
                if (rect.Right <= rect.Left || rect.Bottom <= rect.Top) return false;
            }
            return true;
        }

        S_FORCEINLINE bool IsNestedFocusScope(const Element* el, const Element* scope) { return el != scope && el->Behavior.FocusScope; }

        Element* NavigationRoot()
        {
            auto* ctx = g_Context;
            for (u32 i = ctx->Nav.Depth; i > 0; --i)
                if (ctx->Nav.Scopes[i].Options.Navigation != FocusScopeNavigation::PassThrough)
                    return GetElement(ctx->Nav.Scopes[i].ScopeID);
            return ctx->RootElement;
        }

        bool IsDescendantOf(const Element* el, const Element* ancestor)
        {
            if (!el || !ancestor) return false;
            for (const Element* p = el; p; p = VisualParentOf(p))
                if (p == ancestor) return true;
            return false;
        }

        u32 FindFocusScope(ElementID id)
        {
            const auto& nav = g_Context->Nav;
            for (u32 i = nav.Depth; i > 0; --i)
                if (nav.Scopes[i].ScopeID == id) return i;
            return 0;
        }

        KeyboardFocusInfo FocusFor(const Element* target)
        {
            const auto state = target->Behavior.KeyboardActivatable ? KeyboardFocusState::Active : KeyboardFocusState::Hot;
            return { target->ID, state, target->Behavior.CaptureTab != 0 };
        }

        bool ApplyKeyboardFocus(Element* target)
        {
            if (!IsValidFocusTarget(target)) return false;
            auto& nav = g_Context->Nav;
            if (nav.Depth && !IsDescendantOf(target, NavigationRoot())) return false;
            while (nav.Depth && nav.Current().Options.Navigation == FocusScopeNavigation::PassThrough
                   && !IsDescendantOf(target, GetElement(nav.Current().ScopeID)))
                PopFocusScope(nav.Current().ScopeID);
            nav.Current().Focus = FocusFor(target);
            nav.Current().Initialized = true;
            return true;
        }

        void FocusAndReveal(Element* target)
        {
            if (ApplyKeyboardFocus(target)) ScrollIntoView(target->ID);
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

        Element* FindInTabOrder(Element* tabScope, Element* searchStart, bool forward, bool wrap = true)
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
            bool canWrap = wrap && searchStart != tabScope;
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
                                if (!canWrap) return nullptr;
                                canWrap = false;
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
                            if (!canWrap) return nullptr;
                            canWrap = false;
                            box = deepestLast(tabScope);
                        }
                    }
                }
                if (!box || box == prev) return nullptr;
                if (box != start && IsKeyboardNavCandidate(box, tabScope) && !box->Behavior.SkipTabOrder) return box;
                if (box == start) return nullptr;
            }
        }

        void MoveTabFocus(bool forward)
        {
            auto& nav = g_Context->Nav;
            ElementID origin = {};
            for (;;)
            {
                const auto& current = nav.Current();
                const auto mode = current.Options.Navigation;
                if (mode != FocusScopeNavigation::DismissOnTab)
                {
                    Element* scope = NavigationRoot();
                    if (!scope) return;
                    Element* start = GetElement(current.Focus.TargetID);
                    if (origin.IsValid())
                    {
                        const auto source = Internal::PointerFocusTarget(GetElement(origin));
                        if (source.TargetID.IsValid()) start = GetElement(source.TargetID);
                    }
                    if (!IsDescendantOf(start, scope)) start = scope;
                    const bool wrap = mode != FocusScopeNavigation::DismissAtBoundary;
                    Element* next = FindInTabOrder(scope, start, forward, wrap);
                    if (next || wrap)
                    {
                        FocusAndReveal(next);
                        return;
                    }
                }
                origin = current.Options.Origin;
                PopFocusScope(current.ScopeID);
            }
        }

        void RouteCancel(Event* event)
        {
            auto& nav = g_Context->Nav;
            auto& current = nav.Current();
            if (current.Focus.TabCaptured)
            {
                current.Focus.TabCaptured = false;
            }
            else
            {
                // Leave the event for the focused control only when it owns the local edit.
                if (!nav.Depth || current.Options.HoldsCancel) return;
                const Element* panel = GetElement(current.ScopeID);
                for (const Element* p = GetElement(current.Focus.TargetID); p && p != panel; p = VisualParentOf(p))
                    if (p->Behavior.HandlesCancel) return;
                nav.CancelledScopeID = current.ScopeID;
                PopFocusScope(current.ScopeID);
            }
            SetInputModality(InputModality::Keyboard);
            ConsumeEvent(event);
        }

        void MoveArrowFocus(Element* scope, Element* focusBox)
        {
            Element* arrowRoot = scope;
            for (Element* p = VisualParentOf(focusBox); p; p = VisualParentOf(p))
                if (p->Behavior.ArrowNav != 0 || p == scope) { arrowRoot = p; break; }

            i32 dirX = 0, dirY = 0;
            if (arrowRoot->Behavior.HasArrowNav(ArrowNav::Horizontal))
            {
                if (TakeRootNavAction(Input::Builtins::MoveCharacterNext)) dirX = 1;
                else if (TakeRootNavAction(Input::Builtins::MoveCharacterPrevious)) dirX = -1;
            }
            if (!focusBox->Behavior.HandlesVerticalArrows && arrowRoot->Behavior.HasArrowNav(ArrowNav::Vertical))
            {
                if (TakeRootNavAction(Input::Builtins::MoveDown)) dirY = 1;
                else if (TakeRootNavAction(Input::Builtins::MoveUp)) dirY = -1;
            }
            if (!dirX && !dirY) return;
            FocusAndReveal(FindDirectionalCandidate(arrowRoot, focusBox, dirX, dirY));
        }
    }

    namespace Internal
    {
        KeyboardFocusInfo PointerFocusTarget(const Element* element)
        {
            for (const Element* el = element; el; el = VisualParentOf(el))
            {
                if (el->Behavior.Disabled) break;
                if (IsValidFocusTarget(el)) return FocusFor(el);
            }
            return {};
        }

        void ProcessKeyboardNavFocus()
        {
            auto& nav = g_Context->Nav;
            nav.CancelPressed = false;
            nav.CancelledScopeID = {};
            Element* scope = NavigationRoot();
            if (!scope) return;

            auto& current = nav.Current();
            auto& focus = current.Focus;
            if (nav.Depth && !current.Initialized)
            {
                current.Initialized = true;
                if (Element* root = GetElement(current.ScopeID))
                    FocusAndReveal(FindInTabOrder(root, root, true));
            }

            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Action != Input::Builtins::Cancel) continue;
                nav.CancelPressed = true;
                RouteCancel(evt);
                return;
            }
            if (focus.TabCaptured)
            {
                if (TakeRootNavAction(Input::Builtins::ReleaseKeyboardCapture, false)) focus.TabCaptured = false;
                return;
            }
            if (TakeRootNavAction(Input::Builtins::FocusPrevious)) MoveTabFocus(false);
            else if (TakeRootNavAction(Input::Builtins::FocusNext)) MoveTabFocus(true);
            else if (focus.State == KeyboardFocusState::Hot)
            {
                Element* target = GetElement(focus.TargetID);
                if (IsDescendantOf(target, scope)) MoveArrowFocus(scope, target);
            }
        }

        Element* ResolveKeyboardFocusOverlayTarget()
        {
            if (!IsKeyboardModality()) return nullptr;
            const auto focus = GetKeyboardFocus();
            Element* target = GetElement(focus.TargetID);
            return IsValidFocusTarget(target) ? target : nullptr;
        }

        void PruneKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            auto& nav = ctx->Nav;
            for (u32 i = nav.Depth + 1; i-- > 0;)
            {
                auto& scope = nav.Scopes[i];
                auto& focus = scope.Focus;
                if (focus.TargetID.IsValid())
                {
                    const Element* target = GetElement(focus.TargetID);
                    if (!IsValidFocusTarget(target, true))
                    {
                        focus = {};
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                    else
                    {
                        focus.State = FocusFor(target).State;
                        if (!target->Behavior.CaptureTab) focus.TabCaptured = false;
                    }
                }
                if (i == 0) continue;
                const Element* panel = GetElement(scope.ScopeID);
                const bool lostFocus = i == nav.Depth && scope.Options.Navigation == FocusScopeNavigation::PassThrough && !focus.TargetID.IsValid();
                if (!panel || panel->State.LastFrameUsed != ctx->CurrentFrame || lostFocus)
                {
                    PopFocusScope(scope.ScopeID);
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }
        }

        void RetireElementFocus(ElementID id)
        {
            auto& nav = g_Context->Nav;
            for (u32 i = 0; i <= nav.Depth; ++i)
                if (nav.Scopes[i].Focus.TargetID == id) nav.Scopes[i].Focus = {};
            PopFocusScope(id);
        }
    }

    bool SetKeyboardFocus(ElementID id) { return ApplyKeyboardFocus(GetElement(id)); }

    void ClearKeyboardFocus()
    {
        if (g_Context) g_Context->Nav.Current().Focus = {};
    }

    KeyboardFocusInfo GetKeyboardFocus()
    {
        return g_Context ? g_Context->Nav.Current().Focus : KeyboardFocusInfo{};
    }

    KeyboardFocusInfo GetLogicalFocus()
    {
        if (!g_Context) return {};
        const auto& nav = g_Context->Nav;
        for (u32 i = nav.Depth; i > 0; --i)
        {
            const auto& scope = nav.Scopes[i];
            if (scope.Options.Mode == FocusScopeMode::Independent) return scope.Focus;
            // A context click need not have moved keyboard focus to its source.
            if (scope.Options.Origin.IsValid()) return Internal::PointerFocusTarget(GetElement(scope.Options.Origin));
        }
        return nav.Scopes[0].Focus;
    }

    void PushFocusScope(ElementID scopeID, FocusScopeOptions options)
    {
        if (!g_Context || !scopeID.IsValid()) return;
        auto& nav = g_Context->Nav;
        if (const u32 existing = FindFocusScope(scopeID))
        {
            nav.Scopes[existing].Options = options;
            return;
        }
        S_FAIL_IF(nav.Depth >= KeyboardNavState::MAX_SCOPES, S("Too many nested focus scopes"));
        auto& previous = nav.Current().Focus;
        auto& scope = nav.Scopes[++nav.Depth];
        scope = { .ScopeID = scopeID, .Options = options };
        if (previous.TargetID.IsValid() && IsDescendantOf(GetElement(previous.TargetID), GetElement(scopeID)))
        {
            scope.Focus = previous;
            scope.Initialized = true;
            previous = {};
        }
    }

    void PopFocusScope(ElementID scopeID)
    {
        if (!g_Context || !scopeID.IsValid()) return;
        auto& nav = g_Context->Nav;
        const u32 idx = FindFocusScope(scopeID);
        if (!idx) return;
        for (u32 i = idx; i < nav.Depth; ++i) nav.Scopes[i] = nav.Scopes[i + 1];
        --nav.Depth;
        if (idx <= nav.Depth) return;
        const auto focus = nav.Current().Focus;
        Element* target = GetElement(focus.TargetID);
        if (!IsValidFocusTarget(target) || (nav.Depth && !IsDescendantOf(target, NavigationRoot())))
            ClearKeyboardFocus();
    }

    bool IsFocusScopeActive(ElementID scopeID) { return g_Context && FindFocusScope(scopeID) != 0; }

    bool WasFocusScopeCancelled(ElementID scopeID) { return g_Context && scopeID.IsValid() && g_Context->Nav.CancelledScopeID == scopeID; }

    bool IsInActiveFocusScope(const Element* element) { return g_Context && IsDescendantOf(element, NavigationRoot()); }
}
