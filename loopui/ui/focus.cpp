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

        Element* ActiveFocusScope()
        {
            auto* ctx = g_Context;
            for (u32 i = ctx->Nav.Depth; i > 0; --i)
                if (ctx->Nav.Scopes[i].Options.TrapFocus) return GetElement(ctx->Nav.Scopes[i].ScopeID);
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
            if (nav.Depth && !IsDescendantOf(target, ActiveFocusScope())) return false;
            while (nav.Depth && !nav.Current().Options.TrapFocus && !IsDescendantOf(target, GetElement(nav.Current().ScopeID)))
                PopFocusScope(nav.Current().ScopeID);
            nav.Current().Focus = { target->ID, state };
            nav.Current().Initialized = true;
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
            const auto& top = nav.Current();
            if (nav.Depth)
            {
                if (top.Options.HoldsCancel || !TakeRootNavAction(Input::Builtins::Cancel)) return;
                nav.CancelledScopeID = top.ScopeID;
                PopFocusScope(nav.CancelledScopeID);
            }
            else if (top.Focus.State == KeyboardFocusState::Hot && TakeRootNavAction(Input::Builtins::Cancel))
            {
                ClearKeyboardFocus();
            }
        }
    }

    namespace Internal
    {
        KeyboardFocusInfo PointerFocusTarget(const Element* element)
        {
            for (const Element* el = element; el; el = VisualParentOf(el))
            {
                if (!el->Behavior.KeyboardFocusable) continue;
                const auto state = el->Behavior.KeyboardActivatable ? KeyboardFocusState::Active : KeyboardFocusState::Hot;
                if (IsValidFocusTarget(el, state, false)) return { el->ID, state };
            }
            return {};
        }

        void ProcessKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            auto& nav = ctx->Nav;
            nav.CancelPressed = HasRootNavAction(Input::Builtins::Cancel);
            nav.CancelledScopeID = {};
            Element* scope = ActiveFocusScope();
            if (!scope) return;

            auto& current = nav.Current();
            auto& focus = current.Focus;
            if (!current.Initialized)
            {
                current.Initialized = true;
                Element* root = nav.Depth ? GetElement(current.ScopeID) : scope;
                if (Element* first = root ? FindFirstKeyboardFocusCandidate(root) : nullptr)
                    ApplyKeyboardFocus(first, KeyboardFocusState::Hot);
            }

            Element* focusBox = GetElement(focus.TargetID);
            if (focusBox && !IsDescendantOf(focusBox, scope)) focusBox = nullptr;

            bool restoreActiveFocus = false;
            if (focus.State == KeyboardFocusState::Active && focusBox)
            {
                if (TakeRootNavAction(Input::Builtins::ReleaseKeyboardCapture, false))
                {
                    focus.State = KeyboardFocusState::Hot;
                    return;
                }
                const bool cancelled = HasRootNavAction(Input::Builtins::Cancel);
                restoreActiveFocus = !cancelled && !focusBox->Behavior.CaptureTab
                                     && (HasRootNavAction(Input::Builtins::FocusNext) || HasRootNavAction(Input::Builtins::FocusPrevious));
                if (!cancelled && !restoreActiveFocus) return;
                SetInputModality(InputModality::Keyboard);
                focus.State = KeyboardFocusState::Hot;
                if (cancelled) return;
            }

            if (focus.State != KeyboardFocusState::Active)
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
                    focus.State = KeyboardFocusState::Active;
                }
                else if (MoveKeyboardFocus(scope, focusBox))
                {
                    restoreActiveFocus = false;
                }
            }

            if (restoreActiveFocus) focus.State = KeyboardFocusState::Active;
            if (nav.Current().Focus.State != KeyboardFocusState::Active) HandleKeyboardNavCancel();
        }

        Element* ResolveKeyboardFocusOverlayTarget()
        {
            if (!IsKeyboardModality()) return nullptr;
            const auto focus = GetKeyboardFocus();
            Element* target = GetElement(focus.TargetID);
            return IsValidFocusTarget(target, focus.State, false) ? target : nullptr;
        }

        void PruneKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            auto& nav = ctx->Nav;
            for (u32 i = nav.Depth + 1; i-- > 0;)
            {
                auto& scope = nav.Scopes[i];
                if (i > 0)
                {
                    Element* panel = GetElement(scope.ScopeID);
                    if (!panel || panel->State.LastFrameUsed != ctx->CurrentFrame)
                    {
                        PopFocusScope(scope.ScopeID);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                        continue;
                    }
                }
                auto& focus = scope.Focus;
                if (focus.TargetID.IsValid() && !IsValidFocusTarget(GetElement(focus.TargetID), focus.State, true))
                {
                    focus = {};
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
                if (i == nav.Depth && !scope.Options.TrapFocus && !focus.TargetID.IsValid())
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

    bool SetKeyboardFocus(ElementID key, KeyboardFocusState state) { return ApplyKeyboardFocus(GetElement(key), state); }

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
        if (!IsValidFocusTarget(target, focus.State, false) || (nav.Depth && !IsDescendantOf(target, ActiveFocusScope())))
            ClearKeyboardFocus();
    }

    bool IsFocusScopeActive(ElementID scopeID) { return g_Context && FindFocusScope(scopeID) != 0; }

    bool WasFocusScopeCancelled(ElementID scopeID) { return g_Context && scopeID.IsValid() && g_Context->Nav.CancelledScopeID == scopeID; }

    bool IsInActiveFocusScope(const Element* element) { return g_Context && IsDescendantOf(element, ActiveFocusScope()); }
}
