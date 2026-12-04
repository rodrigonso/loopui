#include "loopui/pch.h"
#include "loopui/ui/components/collections/selection_core.h"
#include "loopui/ui/components/component.h"

namespace UI::SelectionCore
{
    namespace
    {
        constexpr u16 c_dragScrollStepDesign = 15;

        u64 IDAt(const Rows& rows, i64 index) { return index >= 0 && index < rows.Count ? rows.IDAt(rows.Context, index) : 0; }
        i64 IndexOf(const Rows& rows, u64 id) { return id ? rows.IndexOf(rows.Context, id) : -1; }

        bool Shifted(u16 modifiers) { return (modifiers & ::Input::Modifier::Shift) != 0; }

        void SelectSingle(State* state, const Rows& rows, i64 index)
        {
            const u64 id = IDAt(rows, index);
            ListCore::SelectionClear(state->Set);
            if (id) ListCore::SelectionAdd(state->Set, id);
            state->Cursor = id;
            state->Anchor = id;
        }

        void SelectRange(State* state, const Rows& rows, i64 from, i64 to)
        {
            ListCore::SelectionClear(state->Set);
            const i64 lo = max(0LL, min(from, to));
            const i64 hi = min(max(from, to), rows.Count - 1);
            for (i64 i = lo; i <= hi; ++i)
            {
                if (const u64 id = IDAt(rows, i)) ListCore::SelectionAdd(state->Set, id);
            }
        }

        i64 AnchorIndex(State* state, const Rows& rows, u64 fallback)
        {
            i64 anchor = IndexOf(rows, state->Anchor);
            if (anchor >= 0) return anchor;
            state->Anchor = fallback;
            return IndexOf(rows, fallback);
        }
    }

    void Init(State* state, SArena* arena)
    {
        *state = {};
        state->Set = ListCore::MakeSelection(arena);
    }

    void Release(State* state) { ListCore::ReleaseSelection(state->Set); }

    bool Contains(const State* state, u64 id) { return id && ListCore::SelectionContains(state->Set, id); }

    i64 Count(const State* state) { return (i64)ListCore::SelectionCount(state->Set); }

    void Clear(State* state) { SelectOnly(state, 0); }

    void SelectOnly(State* state, u64 id)
    {
        ListCore::SelectionClear(state->Set);
        if (id) ListCore::SelectionAdd(state->Set, id);
        state->Cursor = id;
        state->Anchor = id;
        state->DragAnchor = 0;
        state->DragSelecting = false;
    }

    void SelectAll(State* state, const Rows& rows)
    {
        ListCore::SelectionClear(state->Set);
        state->DragAnchor = 0;
        state->DragSelecting = false;
        u64 first = 0;
        bool cursorFound = false;
        for (i64 i = 0; i < rows.Count; ++i)
        {
            const u64 id = IDAt(rows, i);
            if (!id) continue;
            if (!first) first = id;
            cursorFound = cursorFound || id == state->Cursor;
            ListCore::SelectionAdd(state->Set, id);
        }
        if (!cursorFound) state->Cursor = first;
        state->Anchor = state->Cursor;
    }

    void Click(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect)
    {
        const u64 id = IDAt(rows, index);
        if (!id) return;
        if (multiSelect && ::Input::HasMultiSelectModifier(modifiers))
        {
            ListCore::SelectionToggle(state->Set, id);
            state->Cursor = id;
            state->Anchor = id;
        }
        else if (multiSelect && Shifted(modifiers))
        {
            SelectRange(state, rows, AnchorIndex(state, rows, id), index);
            state->Cursor = id;
        }
        else
        {
            SelectSingle(state, rows, index);
        }
    }

    void PressRow(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect)
    {
        const u64 id = IDAt(rows, index);
        if (!multiSelect || !id || ::Input::HasMultiSelectModifier(modifiers) || Shifted(modifiers)) return;
        state->DragSelecting = true;
        state->DragAnchor = id;
        state->Anchor = id;
    }

    void CursorMoved(State* state, const Rows& rows, u64 previousCursor, u16 modifiers, bool multiSelect)
    {
        if (multiSelect && Shifted(modifiers))
        {
            const i64 anchor = AnchorIndex(state, rows, previousCursor);
            const i64 cursor = IndexOf(rows, state->Cursor);
            if (anchor >= 0 && cursor >= 0) SelectRange(state, rows, anchor, cursor);
        }
        else if (!multiSelect || !::Input::HasMultiSelectModifier(modifiers))
        {
            const i64 cursor = IndexOf(rows, state->Cursor);
            if (cursor >= 0) SelectSingle(state, rows, cursor);
        }
    }

    void UpdateDrag(State* state, const Rows& rows, ListCore::State* core, const Element& scroll, bool multiSelect)
    {
        if (!state->DragSelecting || !multiSelect) return;
        if (!scroll.State.IsKeyboardActive() || !IsMouseButtonDown(::Input::PointerButton::Left))
        {
            state->DragSelecting = false;
            return;
        }
        if (rows.Count <= 0) return;

        const f32 viewportHeight = ListCore::ViewportExtent(core, FlexDirection::Column);
        const f32 mouseY = (f32)(GetMousePosition().Y - scroll.Geometry.ContentRect.Top);
        const i64 hover = max(0LL, min(ListCore::RowIndexAtViewportY(core, mouseY), rows.Count - 1));

        const i64 anchor = IndexOf(rows, state->DragAnchor);
        const u64 hoverID = IDAt(rows, hover);
        if (hoverID != state->DragAnchor)
        {
            if (anchor >= 0) SelectRange(state, rows, anchor, hover);
            if (hoverID) state->Cursor = hoverID;
        }
        else if (anchor >= 0)
        {
            SelectSingle(state, rows, anchor);
        }

        const f32 edgeZone = ListCore::RowHeight(core);
        const f32 step = (f32)Sp(c_dragScrollStepDesign);
        if (mouseY < edgeZone) ListCore::ScrollBy(core, FlexDirection::Column, -step, true);
        else if (mouseY > viewportHeight - edgeZone) ListCore::ScrollBy(core, FlexDirection::Column, step, true);
    }

    void ClearOnEmptyClick(State* state, const ElementResult& bodyResult)
    {
        if (!state->Cursor && Count(state) == 0) return;
        const bool plainClick = bodyResult.Activated() && !::Input::HasMultiSelectModifier(bodyResult.Modifiers) && !Shifted(bodyResult.Modifiers);
        if (bodyResult.Cancelled || plainClick) Clear(state);
    }

    void RequestReveal(State* state, u64 id)
    {
        state->Reveal = id;
        state->RevealBuilds = 3;
        Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    void RevealPending(State* state, const Rows& rows, ListCore::State* core)
    {
        if (!state->Reveal) return;
        const i64 row = IndexOf(rows, state->Reveal);
        if (row >= 0 && ListCore::ViewportExtent(core, FlexDirection::Column) > 0.0f)
        {
            ListCore::EnsureRowVisible(core, row);
            state->Reveal = 0;
            return;
        }
        if (--state->RevealBuilds == 0) state->Reveal = 0;
        else Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }
}
