#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/collections/list_core.h"

namespace UI::SelectionCore
{
    struct Rows
    {
        i64 Count = 0;
        u64 (*IDAt)(const void* context, i64 index) = nullptr;
        i64 (*IndexOf)(const void* context, u64 id) = nullptr;
        const void* Context = nullptr;
    };

    struct State
    {
        ListCore::Selection* Set = nullptr;
        u64 Cursor = 0;
        u64 Anchor = 0;
        u64 DragAnchor = 0;
        u64 Reveal = 0;
        u8 RevealBuilds = 0;
        u8 DragSelecting : 1 = false;
    };

    void Init(State* state, SArena* arena);
    void Release(State* state);

    bool Contains(const State* state, u64 id);
    i64 Count(const State* state);

    void Clear(State* state);
    void SelectOnly(State* state, u64 id);
    void SelectAll(State* state, const Rows& rows);

    void Click(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect);
    void PressRow(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect);
    void CursorMoved(State* state, const Rows& rows, u64 previousCursor, u16 modifiers, bool multiSelect);
    void UpdateDrag(State* state, const Rows& rows, ListCore::State* core, const Element& scroll, bool multiSelect);
    void ClearOnEmptyClick(State* state, const ElementResult& bodyResult);

    void RequestReveal(State* state, u64 id);
    void RevealPending(State* state, const Rows& rows, ListCore::State* core);
}
