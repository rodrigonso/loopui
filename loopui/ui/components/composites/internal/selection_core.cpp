#include "loopui/pch.h"
#include "loopui/ui/components/composites/internal/selection_core.h"

namespace UI::SelectionCore
{
    namespace
    {
        constexpr u16 c_dragScrollStepDesign = 15;

        u64 IDAt(const Rows& rows, i64 index) { return index >= 0 && index < rows.Count ? rows.IDAt(rows.Context, index) : 0; }
        i64 IndexOf(const Rows& rows, u64 id) { return id ? rows.IndexOf(rows.Context, id) : -1; }

        bool Shifted(u16 modifiers) { return (modifiers & ::Input::Modifier::Shift) != 0; }

        void SetAdd(State* state, u64 id)
        {
            if (IdTableSet(&state->Table, id, 1)) state->Revision++;
        }

        void SetToggle(State* state, u64 id)
        {
            if (!IdTableRemove(&state->Table, id)) IdTableSet(&state->Table, id, 1);
            state->Revision++;
        }

        void SetClear(State* state)
        {
            if (state->Table.Count == 0) return;
            IdTableClear(&state->Table);
            state->Revision++;
        }

        void SelectSingle(State* state, const Rows& rows, i64 index)
        {
            const u64 id = IDAt(rows, index);
            SetClear(state);
            if (id) SetAdd(state, id);
            state->Cursor = id;
            state->Anchor = id;
        }

        void SelectRange(State* state, const Rows& rows, i64 from, i64 to)
        {
            SetClear(state);
            const i64 lo = max(0LL, min(from, to));
            const i64 hi = min(max(from, to), rows.Count - 1);
            for (i64 i = lo; i <= hi; ++i)
            {
                if (const u64 id = IDAt(rows, i)) SetAdd(state, id);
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

    void Release(State* state)
    {
        if (!state) return;
        IdTableRelease(&state->Table);
        state->Revision++;
    }

    bool Contains(const State* state, u64 id) { return state && id && IdTableGet(&state->Table, id) != 0; }

    i64 Count(const State* state) { return state ? (i64)state->Table.Count : 0; }

    u32 Revision(const State* state) { return state ? state->Revision : 0; }

    void Clear(State* state) { SelectOnly(state, 0); }

    void SelectOnly(State* state, u64 id)
    {
        SetClear(state);
        if (id) SetAdd(state, id);
        state->Cursor = id;
        state->Anchor = id;
        state->DragAnchor = 0;
        state->DragSelecting = false;
    }

    void SelectAll(State* state, const Rows& rows)
    {
        SetClear(state);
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
            SetAdd(state, id);
        }
        if (!cursorFound) state->Cursor = first;
        state->Anchor = state->Cursor;
    }

    void Retain(State* state, const u64* ids, const u8* keep, i64 count, SArena* scratch)
    {
        if (!state || state->Table.Count == 0) return;
        const IdTable& table = state->Table;

        u8* marks = SArena_PushArray<u8>(scratch, table.Capacity);
        u32 found = 0;
        if (ids)
        {
            for (i64 i = 0; i < count && found < table.Count; ++i)
            {
                const u64 id = ids[i];
                if (!id || (keep && !keep[i])) continue;
                const u32 slot = Internal::IdTableProbe(&table, id);
                if (!table.Values[slot] || marks[slot]) continue;
                marks[slot] = 1;
                found++;
            }
        }
        else
        {
            for (u32 slot = 0; slot < table.Capacity; ++slot)
            {
                if (!table.Values[slot] || table.IDs[slot] > (u64)count) continue;
                marks[slot] = 1;
                found++;
            }
        }
        if (found == table.Count) return;

        u64* kept = SArena_PushArrayRaw<u64>(scratch, found);
        u32 keptCount = 0;
        for (u32 slot = 0; slot < table.Capacity; ++slot)
        {
            if (marks[slot]) kept[keptCount++] = table.IDs[slot];
        }
        SetClear(state);
        for (u32 i = 0; i < keptCount; ++i) SetAdd(state, kept[i]);
    }

    void Click(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect)
    {
        const u64 id = IDAt(rows, index);
        if (!id) return;
        if (multiSelect && ::Input::HasMultiSelectModifier(modifiers))
        {
            SetToggle(state, id);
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

    void HandleRowResult(State* state, const Rows& rows, i64 index, const ElementResult& result, bool multiSelect)
    {
        if (result.Activated()) Click(state, rows, index, result.Modifiers, multiSelect);
        if (result.Activating()) PressRow(state, rows, index, result.Modifiers, multiSelect);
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

    void UpdateDrag(State* state, const Rows& rows, ListCore::State* core, const Element& scroll, bool multiSelect, i64 column)
    {
        if (!state->DragSelecting || !multiSelect) return;
        if (!scroll.State.IsKeyboardActive() || !IsMouseButtonDown(::Input::PointerButton::Left))
        {
            state->DragSelecting = false;
            return;
        }
        if (rows.Count <= 0) return;

        const f32 viewportHeight = ListCore::ViewportExtent(core, FlexDirection::Column);
        const f32 mouseY = (f32)(GetMousePositionInScrollSpace(&scroll).Y - scroll.Geometry.ContentRect.Top);
        const i64 row = ListCore::RowIndexAtViewportY(core, mouseY);
        const i64 hover = clamp(row * rows.Columns + column, 0LL, rows.Count - 1);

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
        const f32 step = ToPhysical((f32)Sp(c_dragScrollStepDesign));
        if (mouseY < edgeZone) ListCore::ScrollVertical(core, -step, true);
        else if (mouseY > viewportHeight - edgeZone) ListCore::ScrollVertical(core, step, true);
    }

    void ClearOnEmptyClick(State* state, const ElementResult& bodyResult)
    {
        if (!state->Cursor && Count(state) == 0) return;
        const bool plainClick = bodyResult.Activated() && !::Input::HasMultiSelectModifier(bodyResult.Modifiers) && !Shifted(bodyResult.Modifiers);
        const bool cancelled = ConsumeKeys(bodyResult, [](const KeyboardOp& op) { return op.Kind == KeyboardOpKind::Cancel; });
        if (cancelled || plainClick) Clear(state);
    }

    void RequestReveal(State* state, u64 id)
    {
        state->Reveal = id;
        state->RevealBuilds = 3;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void RevealPending(State* state, const Rows& rows, ListCore::State* core)
    {
        if (!state->Reveal) return;
        const i64 index = IndexOf(rows, state->Reveal);
        if (index >= 0 && ListCore::ViewportExtent(core, FlexDirection::Column) > 0.0f)
        {
            ListCore::EnsureRowVisible(core, index / rows.Columns);
            state->Reveal = 0;
            return;
        }
        if (--state->RevealBuilds == 0) state->Reveal = 0;
        else UI::RequestNextFrame(UI::FrameReason::Input);
    }
}
