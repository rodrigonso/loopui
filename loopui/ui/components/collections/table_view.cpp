#include "loopui/pch.h"
#include "loopui/ui/components/collections/table_view.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/collections/grid_core.h"
#include "loopui/ui/components/collections/selection_core.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/scrollbar.h"
#include "loopui/ui/components/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::TableView
{
    struct State
    {
        ListCore::State* Core = nullptr;
        SelectionCore::State Sel = {};
        GridCore::State* GridState = nullptr;
        i64 ItemCount = 0;
        SArray<u64> RowIDStore = {};
        SArray<u8> RowSelectableStore = {};
        u64* RowIDs = nullptr;      // RowIDStore's data, which never moves
        u8* RowSelectable = nullptr; // RowSelectableStore's
        i64 BuiltFirst = 0;
        i64 BuiltEnd = 0;

        u32 CheckedRevision = 0;
        u64 CheckedSelectedRowID = 0;
        u64 CheckedAnchorRowID = 0;
        u64 CheckedDragAnchorRowID = 0;
        const u64* SyncedRowIDs = nullptr;
        const u8* SyncedRowSelectable = nullptr;
        u64 SyncedRowsRevision = 0;

        u8 HasRowIDs : 1 = false;
        u8 HasRowSelectable : 1 = false;
        u8 RowsChecked : 1 = false;
        u8 FitHeight : 1 = false;

        Element* _FrameOuter = nullptr;
        Color _FrameRowBackground = {};
        i32 _FrameCurrentColumn = -1;
        i64 _FrameCurrentRow = -1;
        Params _FrameParams = {};

        u8 _FrameBodyStarted : 1 = false;
        u8 _FocusRequested : 1 = false;
        u8 _FrameKeyboardFocusable : 1 = true;
    };

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushStruct(arena, State);
        *state = {};
        state->Core = ListCore::MakeState(arena);
        SelectionCore::Init(&state->Sel, arena);
        state->GridState = GridCore::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        ListCore::ReleaseState(state->Core);
        SelectionCore::Release(&state->Sel);
        GridCore::ReleaseState(state->GridState);
        SArray_ReleaseOwned(&state->RowIDStore);
        SArray_ReleaseOwned(&state->RowSelectableStore);
        state->RowIDs = nullptr;
        state->RowSelectable = nullptr;
        state->ItemCount = 0;
        state->RowsChecked = false;
        state->SyncedRowIDs = nullptr;
        state->SyncedRowSelectable = nullptr;
        state->SyncedRowsRevision = 0;
    }

    static i64 FindRowIndex(const State* state, u64 rowID)
    {
        if (rowID == 0) return -1;
        for (i64 i = 0; i < state->ItemCount; i++)
        {
            if (state->RowIDs[i] == rowID) return i;
        }
        return -1;
    }

    static bool IsSelectableRow(const State* state, i64 rowIndex)
    {
        return rowIndex >= 0 && rowIndex < state->ItemCount &&
            state->RowIDs[rowIndex] != 0 && state->RowSelectable[rowIndex] != 0;
    }

    static SelectionCore::Rows RowsOf(const State* state)
    {
        SelectionCore::Rows rows = {};
        rows.Count = state->ItemCount;
        rows.IDAt = [](const void* context, i64 index)
        {
            const State* table = (const State*)context;
            return IsSelectableRow(table, index) ? table->RowIDs[index] : 0;
        };
        rows.IndexOf = [](const void* context, u64 id) { return FindRowIndex((const State*)context, id); };
        rows.Context = state;
        return rows;
    }

    u64 GetCursorRowID(const State* state) { return state ? state->Sel.Cursor : 0; }

    void SetCursorRowID(State* state, u64 rowID)
    {
        if (!state) return;
        i64 rowIndex = FindRowIndex(state, rowID);
        if (rowIndex >= 0 && !IsSelectableRow(state, rowIndex)) rowID = 0;
        state->Sel.Cursor = rowID;
    }

    void SelectOnlyRow(State* state, u64 rowID)
    {
        if (!state) return;
        i64 rowIndex = FindRowIndex(state, rowID);
        if (rowIndex >= 0 && !IsSelectableRow(state, rowIndex)) rowID = 0;
        SelectionCore::SelectOnly(&state->Sel, rowID);
    }

    bool IsRowSelected(const State* state, u64 rowID) { return state && SelectionCore::Contains(&state->Sel, rowID); }

    void RevealRow(State* state, u64 rowID, bool select)
    {
        if (!state || rowID == 0) return;
        if (select) SelectOnlyRow(state, rowID);
        else SetCursorRowID(state, rowID);
        SelectionCore::RequestReveal(&state->Sel, rowID);
    }

    static void RevealPending(ListCore::State* core, void* context)
    {
        State* state = (State*)context;
        SelectionCore::RevealPending(&state->Sel, RowsOf(state), core);
    }

    i64 SelectionCount(const State* state) { return state ? SelectionCore::Count(&state->Sel) : 0; }

    void RequestFocus(State* state)
    {
        if (state) state->_FocusRequested = true;
    }

    f32 RowHeight(const State* state) { return state ? ListCore::RowHeight(state->Core) : 0.0f; }

    f32 DefaultRowHeight(ComponentSize size) { return ComputeControlHeight(size); }

    i64 FirstVisibleRow(const State* state) { return state ? ListCore::FirstVisibleRow(state->Core) : 0; }

    i64 LastVisibleRow(const State* state) { return state ? ListCore::LastVisibleRow(state->Core) : 0; }

    bool SortChanged(const State* state) { return state ? GridCore::SortChanged(state->GridState) : false; }

    i32 SortClickedColumn(const State* state) { return state ? GridCore::SortClickedColumn(state->GridState) : -1; }

    SortDirection SortClickedDirection(const State* state)
    {
        return state ? GridCore::SortClickedDirection(state->GridState) : SortDirection::None;
    }

    bool HeaderRightClicked(const State* state) { return state ? GridCore::HeaderRightClicked(state->GridState) : false; }


    void Navigate(State* state, i64 itemCount, const Input::NavigateInfo& nav)
    {
        if (!state || itemCount <= 0) return;
        if (!nav.Valid) return;

        i64 row = FindRowIndex(state, state->Sel.Cursor);
        const auto selectable = [](const void* context, i64 index) { return IsSelectableRow((const State*)context, index); };
        if (ListCore::Navigate(state->Core, nav, &row, selectable, state) && row >= 0) state->Sel.Cursor = state->RowIDs[row];
    }

    static void EnsureRowCapacity(State* state, i64 itemCount)
    {
        S_FAIL_IF(itemCount > (i64)UINT32_MAX, S("A TableView holds at most 4294967295 rows"));
        if (state->RowIDs && (u64)itemCount <= state->RowIDStore.Capacity) return;
        if (!state->RowIDStore.OwnedArena)
        {
            state->RowIDStore = SArray_MakeOwned<u64>(64, "table row ids");
            state->RowSelectableStore = SArray_MakeOwned<u8>(64, "table rows selectable");
        }
        SArray_Reserve(&state->RowIDStore, (u32)itemCount);
        SArray_Reserve(&state->RowSelectableStore, (u32)itemCount);
        state->RowIDs = state->RowIDStore.Data;
        state->RowSelectable = state->RowSelectableStore.Data;
        state->ItemCount = -1;
    }


    static void TableViewSyncRows(State* state, const u64* rowIDs, const u8* rowSelectable, i64 itemCount, u64 rowsRevision, SArena* scratch)
    {
        itemCount = max(itemCount, (i64)0);
        const bool revisionUnchanged = rowsRevision != 0 && rowsRevision == state->SyncedRowsRevision && itemCount == state->ItemCount
            && rowIDs == state->SyncedRowIDs && rowSelectable == state->SyncedRowSelectable && state->RowIDs != nullptr;
        bool changed = false;
        if (revisionUnchanged) goto reset_built;

        EnsureRowCapacity(state, itemCount);
        {
            const bool rewrite = itemCount != state->ItemCount;
            changed = rewrite || (rowIDs != nullptr) != state->HasRowIDs || (rowSelectable != nullptr) != state->HasRowSelectable;
            if (rowIDs)
            {
                if (changed || memcmp(state->RowIDs, rowIDs, sizeof(u64) * itemCount) != 0)
                {
                    memcpy(state->RowIDs, rowIDs, sizeof(u64) * itemCount);
                    changed = true;
                }
            }
            else if (changed)
            {
                memset(state->RowIDs, 0, sizeof(u64) * itemCount);
            }
            else if (state->BuiltFirst < state->BuiltEnd)
            {
                memset(state->RowIDs + state->BuiltFirst, 0, sizeof(u64) * (state->BuiltEnd - state->BuiltFirst));
                changed = true;
            }
            if (rowSelectable)
            {
                if (rewrite || !state->HasRowSelectable || memcmp(state->RowSelectable, rowSelectable, itemCount) != 0)
                {
                    memcpy(state->RowSelectable, rowSelectable, itemCount);
                    changed = true;
                }
            }
            else if (rewrite || state->HasRowSelectable)
            {
                memset(state->RowSelectable, 1, itemCount);
            }
        }

        state->ItemCount = itemCount;
        state->HasRowIDs = rowIDs != nullptr;
        state->HasRowSelectable = rowSelectable != nullptr;
        state->SyncedRowIDs = rowIDs;
        state->SyncedRowSelectable = rowSelectable;
        state->SyncedRowsRevision = rowsRevision;

    reset_built:
        state->BuiltFirst = 0;
        state->BuiltEnd = 0;

        SelectionCore::State& sel = state->Sel;
        if (!changed && state->RowsChecked && state->CheckedRevision == ListCore::SelectionRevision(sel.Set) &&
            state->CheckedSelectedRowID == sel.Cursor && state->CheckedAnchorRowID == sel.Anchor && state->CheckedDragAnchorRowID == sel.DragAnchor)
        {
            return;
        }

        ListCore::SelectionRetain(sel.Set, state->RowIDs, state->RowSelectable, itemCount, scratch);

        if (!IsSelectableRow(state, FindRowIndex(state, sel.Cursor))) sel.Cursor = 0;
        if (!IsSelectableRow(state, FindRowIndex(state, sel.Anchor))) sel.Anchor = 0;
        if (!IsSelectableRow(state, FindRowIndex(state, sel.DragAnchor)))
        {
            sel.DragAnchor = 0;
            sel.DragSelecting = false;
        }

        state->RowsChecked = true;
        state->CheckedRevision = ListCore::SelectionRevision(sel.Set);
        state->CheckedSelectedRowID = sel.Cursor;
        state->CheckedAnchorRowID = sel.Anchor;
        state->CheckedDragAnchorRowID = sel.DragAnchor;
    }


    static bool HandleCoreEvent(ListCore::State* core, Event* event, void* context)
    {
        State* state = (State*)context;
        auto& params = state->_FrameParams;
        Element* scroll = ListCore::ScrollElement(core);

        bool canNavigate = scroll && scroll->State.IsKeyboardActive() && params.ItemCount > 0;
        if (!canNavigate || event->Kind != EventKind::Action) return false;

        if (event->Semantics.Kind == Input::Semantic::Navigate)
        {
            const u64 previous = state->Sel.Cursor;
            Navigate(state, params.ItemCount, NavigateFromEvent(*event));
            if (state->Sel.Cursor == previous) return false;
            SelectionCore::CursorMoved(&state->Sel, RowsOf(state), previous, event->Modifiers, params.MultiSelect);
            return true;
        }

        if (event->Semantics.Kind == Input::Semantic::Edit && event->Semantics.Op == Input::EditOp::SelectAll && params.MultiSelect)
        {
            SelectionCore::SelectAll(&state->Sel, RowsOf(state));
            return true;
        }

        return false;
    }

    static void EmitTableViewBody(State* state)
    {
        auto& params = state->_FrameParams;
        bool fitHeight = state->FitHeight;
        bool fixedColumns = GridCore::FixedColumns(state->GridState);

        Element& body = MakeElement(S("__tv_body"), ElementOptions{}
                                                        .Width(SizeFill())
                                                        .Height(fitHeight ? SizeFit() : SizeFill())
                                                        .FlexGrow(fitHeight ? (u16)0 : (u16)1)
                                                        .Row()
                                                        .Overflow(Overflow::Hidden));
        BeginParent(&body);

        ElementOptions scrollOptions = ElementOptions{}
                                           .Width(SizeFill())
                                           .Height(fitHeight ? SizeFit() : SizeFill())
                                           .FlexGrow(fitHeight ? (u16)0 : (u16)1)
                                           .Column()
                                           .Overflow((fitHeight && !fixedColumns) ? Overflow::Hidden : Overflow::Scroll)
                                           .KeyboardActivatable(state->_FrameKeyboardFocusable)
                                           .SuppressKeyboardFocusRing(state->_FrameOuter->Behavior.SuppressKeyboardFocusRing)
                                           .Clickable();
        if (params.BodyPadding) scrollOptions.Layout.Padding = *params.BodyPadding;
        scrollOptions.Style.RenderForeground = GridCore::RenderBodyColumnOverlays;

        ListCore::Params coreParams = {};
        coreParams.ItemCount = params.ItemCount;
        coreParams.RowHeight = params.RowHeight;
        coreParams.DividerSpacing = params.DividerSpacing;
        coreParams.DividerThickness = params.DividerThickness;
        coreParams.DividerColor = params.DividerColor;
        coreParams.AlternatingRows = params.AlternatingRows;
        coreParams.RowSnap = params.RowSnap;

        ListCore::Options coreOptions = {};
        coreOptions.Type = &ElementTypeOf<GridCore::OverlayResult>;
        coreOptions.ScrollOptions = scrollOptions;
        if (fixedColumns) coreOptions.RowWidth = SizePixels(GridCore::RowWidthPixels(state->GridState));
        coreOptions.HandleEvent = HandleCoreEvent;
        coreOptions.EventContext = state;
        coreOptions.BeforeResolve = RevealPending;
        coreOptions.BeforeResolveContext = state;

        Element& scroll = ListCore::BeginBuild(S("__tv_scroll_content"), state->Core, coreParams, coreOptions);
        scroll.DataAs<GridCore::OverlayResult>().Grid = state->GridState;

        state->_FrameCurrentRow = ListCore::FirstVisibleRow(state->Core);
        state->_FrameBodyStarted = true;

        SelectionCore::UpdateDrag(&state->Sel, RowsOf(state), state->Core, scroll, params.MultiSelect);

        if (state->_FocusRequested)
        {
            state->_FocusRequested = false;
            SetKeyboardFocus(scroll.ID, KeyboardFocusState::Active);
        }
    }

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options)
    {
        SArena* frameArena = GetArena();
        state->_FrameKeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);

        ElementOptions outerOpts =
            MergeElementOptions(static_cast<const ElementOptions&>(options), ListCore::SurfaceDefaults(FlexDirection::Column));
        outerOpts.Layout.Direction = FlexDirection::Column;
        outerOpts.Layout.Overflow = Overflow::Hidden;
        outerOpts.Behavior.MouseClickable = true;

        Element& outer = MakeElement<Result>(id, outerOpts);
        BeginParent(&outer);

        TableViewSyncRows(state, params.RowIDs, params.RowSelectable, params.ItemCount, params.RowsRevision, frameArena);
        state->FitHeight = (outer.Layout.Height.Kind == SizeKind::Fit);

        f32 outerWidth = (f32)(outer.Geometry.ContentRect.Right - outer.Geometry.ContentRect.Left);
        Color opaqueBase = ListCore::OpaqueRowColor(outer.Style.BackgroundColor, params.AlternatingRows, 0);
        GridCore::BeginFrame(state->GridState, state->Core, GridCore::ParamsOf(params, options._Size, opaqueBase), outerWidth);

        state->_FrameParams = params;
        if (state->_FrameParams.RowHeight <= 0.0f)
        {
            state->_FrameParams.RowHeight = DefaultRowHeight(EffectiveComponentSize(options._Size));
        }
        state->_FrameOuter = &outer;
        state->_FrameCurrentColumn = -1;
        state->_FrameBodyStarted = false;

        if (params.CustomHeader)
        {
            return outer;
        }

        if (params.ShowHeader && params.ColumnCount > 0)
        {
            GridCore::EmitDefaultHeader(state->GridState);
            EmitTableViewBody(state);
        }
        else
        {
            EmitTableViewBody(state);
        }

        return outer;
    }

    Element& BeginRow(State* state, u64 rowID, const ElementOptions& options)
    {
        state->_FrameCurrentColumn = 0;
        i64 rowIndex = state->_FrameCurrentRow;

        if (rowIndex >= 0 && rowIndex < state->ItemCount && state->RowIDs[rowIndex] != rowID)
        {
            state->RowIDs[rowIndex] = rowID;
            if (state->BuiltFirst >= state->BuiltEnd)
            {
                state->BuiltFirst = rowIndex;
                state->BuiltEnd = rowIndex + 1;
            }
            else
            {
                state->BuiltFirst = min(state->BuiltFirst, rowIndex);
                state->BuiltEnd = max(state->BuiltEnd, rowIndex + 1);
            }
        }

        const bool isSelectable = IsSelectableRow(state, rowIndex);
        const bool isCursor = isSelectable && rowID == state->Sel.Cursor;
        const bool isSelected = isSelectable && SelectionCore::Contains(&state->Sel, rowID);

        ElementOptions defaults = {};
        defaults.Style.BorderRadius = state->_FrameOuter->Style.BorderRadius;
        if (isCursor || isSelected)
        {
            defaults.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Selection);
            defaults.Behavior.Selected = true;
        }

        ElementOptions merged = MergeElementOptions(options, defaults);
        merged.Layout.Width =
            GridCore::FixedColumns(state->GridState) ? SizePixels(GridCore::RowWidthPixels(state->GridState)) : SizeFill();
        merged.Layout.Height = SizePixels((u16)ListCore::RowHeight(state->Core));
        merged.Layout.Direction = FlexDirection::Row;
        merged.Layout.AlignItems = AlignItems::Stretch;
        merged.Behavior.Hoverable = isSelectable;
        merged.Behavior.MouseClickable = true;

        if (GridCore::FrozenCount(state->GridState) > 0)
        {
            Color rowBase =
                ListCore::OpaqueRowColor(state->_FrameOuter->Style.BackgroundColor, state->_FrameParams.AlternatingRows, rowIndex);
            state->_FrameRowBackground = ListCore::CompositeOver(rowBase, merged.Style.BackgroundColor.Or(Color{}));
        }

        Element& row = MakeElement<Collections::RowResult>(KeyedID(S("__row"), rowID), merged);
        row.DataAs<Collections::RowResult>() = { rowID, rowIndex, isCursor || isSelected };
        BeginParent(&row);

        GridCore::EmitFrozenSpacer(state->GridState);
        return row;
    }

    ElementResult EndRow(State* state)
    {
        Element* row = GetCurrentParent();
        i64 rowIndex = state->_FrameCurrentRow;
        state->_FrameCurrentColumn = -1;
        state->_FrameCurrentRow++;
        EndParent();
        ElementResult result = ResultFromElement(row);

        const SelectionCore::Rows rows = RowsOf(state);
        const bool multiSelect = state->_FrameParams.MultiSelect;
        if (result.Activated()) SelectionCore::Click(&state->Sel, rows, rowIndex, result.Modifiers, multiSelect);
        if (result.Activating()) SelectionCore::PressRow(&state->Sel, rows, rowIndex, result.Modifiers, multiSelect);
        return result;
    }

    Element& BeginCell(State* state, const ElementOptions& options)
    {
        i32 col = state->_FrameCurrentColumn;
        Element& cell = GridCore::BeginCell(state->GridState, col, state->_FrameRowBackground, options);
        state->_FrameCurrentColumn = col + 1;
        return cell;
    }

    ElementResult EndCell(State* state) { return GridCore::EndCell(state->GridState, state->_FrameCurrentColumn - 1); }

    Result EndBuild(State* state)
    {
        GridCore::EndFrame(state->GridState);

        ElementResult coreResult =
            ListCore::EndBuild(state->Core, S("__tv_scrollbar"), GridCore::FixedColumns(state->GridState) ? S("__tv_hscrollbar") : nullptr);

        SelectionCore::ClearOnEmptyClick(&state->Sel, coreResult);

        GridCore::SetViewportWidth(state->GridState, ListCore::ViewportExtent(state->Core, FlexDirection::Row));

        EndParent();

        EndParent();
        ResultFromElement(state->_FrameOuter);

        state->_FrameOuter->DataAs<Result>() = { state->_FrameParams.ItemCount, FirstVisibleRow(state), LastVisibleRow(state),
            state->Sel.Cursor, SelectionCount(state) };
        return MakeResult<Result>(coreResult, state->_FrameOuter);
    }

    Element& BeginHeader(State* state) { return GridCore::BeginHeader(state->GridState); }

    ElementResult EndHeader(State* state)
    {
        ElementResult result = GridCore::EndHeader(state->GridState);
        if (!state->_FrameBodyStarted)
        {
            EmitTableViewBody(state);
        }

        return result;
    }

    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options)
    {
        return GridCore::BeginHeaderCell(state->GridState, col, options);
    }

    ElementResult EndHeaderCell(State* state) { return GridCore::EndHeaderCell(state->GridState); }
}
