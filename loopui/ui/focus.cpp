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

        bool IsValidFocusTarget(const Element* target, bool requireCurrentFrame = false)
        {
            if (!target || !target->Behavior.KeyboardFocusable) return false;
            return GetCurrentFrame() - target->State.LastFrameUsed <= (requireCurrentFrame ? 0u : 1u);
        }

        Element* FocusableAncestor(Element* element)
        {
            for (Element* p = element; p && !p->Behavior.Disabled; p = VisualParentOf(p))
                if (IsValidFocusTarget(p)) return p;
            return nullptr;
        }

        bool IsKeyboardNavCandidate(const Element* el, const Element* scope)
        {
            if (el == scope || !IsValidFocusTarget(el)) return false;
            if (el->Internal.Visible) return true;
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
            if (!target) return {};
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
                    if (rect.Right <= rect.Left || rect.Bottom <= rect.Top) return descend;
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

        Element* StepTabOrder(Element* scope, Element* node, bool forward)
        {
            if (forward)
            {
                if (!IsNestedFocusScope(node, scope) && FirstChildOf(node)) return FirstChildOf(node);
                for (Element* p = node; p && p != scope; p = VisualParentOf(p))
                    if (Element* sibling = NextSiblingOf(p)) return sibling;
                return scope;
            }

            if (node != scope)
            {
                if (!PrevSiblingOf(node)) return VisualParentOf(node);
                node = PrevSiblingOf(node);
            }
            while (!IsNestedFocusScope(node, scope) && LastChildOf(node)) node = LastChildOf(node);
            return node;
        }

        Element* FindInTabOrder(Element* scope, Element* start, bool forward, bool wrap = true)
        {
            Element* node = start;
            for (;;)
            {
                node = StepTabOrder(scope, node, forward);
                if (!node || node == start) return nullptr;
                if (node == scope)
                {
                    if (!wrap) return nullptr;
                    wrap = false;
                    continue;
                }
                if (!node->Behavior.SkipTabOrder && IsKeyboardNavCandidate(node, scope)) return node;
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
                    Element* start = origin.IsValid() ? FocusableAncestor(GetElement(origin)) : nullptr;
                    if (!start) start = GetElement(current.Focus.TargetID);
                    if (!IsDescendantOf(start, scope)) start = scope;
                    const bool wrap = mode != FocusScopeNavigation::DismissAtBoundary;
                    if (Element* next = FindInTabOrder(scope, start, forward, wrap)) return FocusAndReveal(next);
                    if (wrap) return;
                }
                origin = current.Options.Origin;
                PopFocusScope(current.ScopeID);
            }
        }

        void ReleaseTab(KeyboardFocusInfo* focus)
        {
            focus->TabCaptured = false;
            focus->TabReleased = true;
        }

        void RouteCancel(Event* event)
        {
            auto& nav = g_Context->Nav;
            auto& current = nav.Current();
            if (current.Focus.TabCaptured)
            {
                ReleaseTab(&current.Focus);
            }
            else
            {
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
    }

    namespace Internal
    {
        KeyboardFocusState FocusOnPress(Element* element)
        {
            Element* target = FocusableAncestor(element);
            if (!ApplyKeyboardFocus(target) || target != element) return KeyboardFocusState::None;
            return g_Context->Nav.Current().Focus.State;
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

            Event* event = nav.Boundary;
            if (!event) return;
            const auto action = event->Action;
            if (action == Input::Builtins::Cancel)
            {
                nav.CancelPressed = true;
                return RouteCancel(event);
            }
            if (focus.TabCaptured)
            {
                if (action == Input::Builtins::ReleaseKeyboardCapture)
                {
                    ReleaseTab(&focus);
                    SetInputModality(InputModality::Keyboard);
                    ConsumeEvent(event);
                }
                return;
            }
            if (event->Modifiers & (::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super)) return;
            if (action == Input::Builtins::FocusPrevious || action == Input::Builtins::FocusNext)
            {
                SetInputModality(InputModality::Keyboard);
                ConsumeEvent(event);
                MoveTabFocus(action == Input::Builtins::FocusNext);
            }
        }

        Element* ArrowFocusRoot(const Event& event)
        {
            const auto& nav = g_Context->Nav;
            const auto focus = GetKeyboardFocus();
            if (nav.Boundary != &event || focus.State != KeyboardFocusState::Hot || focus.TabCaptured) return nullptr;
            if (event.Modifiers & (::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super)) return nullptr;
            const auto move = Input::Internal::GetCommand(event.Action).Navigate;
            if (!move.Valid || move.DeltaUnit != Input::Unit::Char) return nullptr;

            Element* scope = NavigationRoot();
            const Element* target = GetElement(focus.TargetID);
            if (!IsDescendantOf(target, scope)) return nullptr;
            Element* root = scope;
            for (Element* p = VisualParentOf(target); p; p = VisualParentOf(p))
                if (p->Behavior.ArrowNav != 0 || p == scope) { root = p; break; }
            return root->Behavior.HasArrowNav(move.DeltaX ? ArrowNav::Horizontal : ArrowNav::Vertical) ? root : nullptr;
        }

        void MoveArrowFocus()
        {
            Event* event = g_Context->Nav.Boundary;
            Element* root = event ? ArrowFocusRoot(*event) : nullptr;
            if (!root) return;
            const auto move = Input::Internal::GetCommand(event->Action).Navigate;
            SetInputModality(InputModality::Keyboard);
            ConsumeEvent(event);
            FocusAndReveal(FindDirectionalCandidate(root, GetElement(GetKeyboardFocus().TargetID), move.DeltaX, move.DeltaY));
            UI::RequestNextFrame(UI::FrameReason::Input);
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
                        focus.TabCaptured = target->Behavior.CaptureTab && !focus.TabReleased;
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
            if (scope.Options.Origin.IsValid()) return FocusFor(FocusableAncestor(GetElement(scope.Options.Origin)));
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
