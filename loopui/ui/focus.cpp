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
    }

    namespace Internal
    {
        void ProcessKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            auto& nav = ctx->Nav;
            nav.CancelPressed = HasRootNavAction(Input::Builtins::Cancel);
            nav.CancelledScopeID = {};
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

        void RetireElementFocus(ElementID id)
        {
            auto& nav = g_Context->Nav;
            if (nav.FocusID == id) ClearKeyboardFocus();
            if (FindFocusScope(id) >= 0) PopFocusScope(id);
        }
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
}
