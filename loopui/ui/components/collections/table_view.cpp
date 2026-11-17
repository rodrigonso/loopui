#include "loopui/pch.h"
#include "loopui/ui/components/collections/table_view.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/collections/grid_core.h"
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
        ListCore::Selection* Selection = nullptr;
        GridCore::State* GridState = nullptr;
        u64 SelectedRowID = 0;
        i64 ItemCount = 0;

        u64 AnchorRowID = 0;

        // Drag-to-select state used only when Params::MultiSelect is enabled.
        u64 DragAnchorRowID = 0;
        u8 DragSelecting : 1 = false;

        // A copy of Params::RowIDs/RowSelectable for navigation and range selection. Without RowIDs, the ids
        // are zero except for the rows BeginRow built since the last sync, in [BuiltFirst, BuiltEnd).
        SArena RowArena = {};
        u64* RowIDs = nullptr;
        u8* RowSelectable = nullptr;
        i64 RowCapacity = 0;
        i64 BuiltFirst = 0;
        i64 BuiltEnd = 0;

        // Selection, cursor and anchors as last checked against the rows; unchanged ones skip the check.
        u32 CheckedRevision = 0;
        u64 CheckedSelectedRowID = 0;
        u64 CheckedAnchorRowID = 0;
        u64 CheckedDragAnchorRowID = 0;

        u8 HasRowIDs : 1 = false;
        u8 HasRowSelectable : 1 = false;
        u8 RowsChecked : 1 = false;
        u8 FitHeight : 1 = false; // true when outer uses SizeFit height

        // Frame-scoped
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
        state->Selection = ListCore::MakeSelection(arena);
        state->GridState = GridCore::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        ListCore::ReleaseState(state->Core);
        ListCore::ReleaseSelection(state->Selection);
        GridCore::ReleaseState(state->GridState);
        SArena_Release(&state->RowArena);
        state->RowIDs = nullptr;
        state->RowSelectable = nullptr;
        state->RowCapacity = 0;
        state->ItemCount = 0;
        state->RowsChecked = false;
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

    static i64 FindSelectableRow(const State* state, i64 start, i8 direction)
    {
        if (!state || direction == 0) return -1;
        for (i64 row = start; row >= 0 && row < state->ItemCount; row += direction)
        {
            if (IsSelectableRow(state, row)) return row;
        }
        return -1;
    }

    static void TableViewClearSelectionState(State* state)
    {
        ListCore::SelectionClear(state->Selection);
        state->AnchorRowID = 0;
        state->DragAnchorRowID = 0;
        state->DragSelecting = false;
    }

    // Clears the selection set, anchors, and cursor so no row remains highlighted.
    static void TableViewClearAll(State* state)
    {
        TableViewClearSelectionState(state);
        state->SelectedRowID = 0;
    }

    u64 GetCursorRowID(const State* state) { return state ? state->SelectedRowID : 0; }

    void SetCursorRowID(State* state, u64 rowID)
    {
        if (!state) return;
        i64 rowIndex = FindRowIndex(state, rowID);
        if (rowIndex >= 0 && !IsSelectableRow(state, rowIndex)) rowID = 0;
        state->SelectedRowID = rowID;
    }

    void SelectOnlyRow(State* state, u64 rowID)
    {
        if (!state) return;
        i64 rowIndex = FindRowIndex(state, rowID);
        if (rowIndex >= 0 && !IsSelectableRow(state, rowIndex)) rowID = 0;
        TableViewClearSelectionState(state);
        state->SelectedRowID = rowID;
        state->AnchorRowID = rowID;
        if (rowID != 0) ListCore::SelectionAdd(state->Selection, rowID);
    }

    bool IsRowSelected(const State* state, u64 rowID)
    {
        if (!state || rowID == 0) return false;
        return ListCore::SelectionContains(state->Selection, rowID);
    }

    i64 SelectionCount(const State* state) { return state ? (i64)ListCore::SelectionCount(state->Selection) : 0; }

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

    static constexpr u16 c_scrollStepDesign = 15;

    void Navigate(State* state, i64 itemCount, const Input::NavigateInfo& nav)
    {
        if (!state || itemCount <= 0) return;
        if (!nav.Valid) return;

        i64 previousPos = FindRowIndex(state, state->SelectedRowID);
        i64 newPos = previousPos;
        if (newPos < 0) newPos = 0;
        if (!ListCore::Navigate(state->Core, itemCount, nav, &newPos)) return;

        if (!IsSelectableRow(state, newPos))
        {
            i8 direction = newPos < previousPos ? -1 : 1;
            i64 selectable = FindSelectableRow(state, newPos, direction);
            if (selectable < 0)
            {
                selectable = FindSelectableRow(state, newPos, (i8)-direction);
            }
            if (selectable < 0) return;
            newPos = selectable;
        }

        state->SelectedRowID = state->RowIDs[newPos];
        ListCore::EnsureRowVisible(state->Core, newPos);
        state->ItemCount = itemCount;
    }

    static void EnsureRowCapacity(State* state, i64 itemCount)
    {
        if (itemCount <= state->RowCapacity && state->RowIDs) return;
        i64 capacity = max(state->RowCapacity * 2, max(itemCount, (i64)64));
        SArena_Release(&state->RowArena);
        state->RowArena = SArena_MakeWithReserve((size_t)capacity * (sizeof(u64) + sizeof(u8)) + 64);
        state->RowIDs = (u64*)SArena_Alloc(&state->RowArena, sizeof(u64) * capacity, alignof(u64));
        state->RowSelectable = (u8*)SArena_Alloc(&state->RowArena, sizeof(u8) * capacity, alignof(u8));
        state->RowCapacity = capacity;
        state->ItemCount = -1; // the new arrays hold nothing yet
    }

    static void TableViewSelectSingle(State* state, i64 rowIndex)
    {
        ListCore::SelectionClear(state->Selection);
        u64 rowID = IsSelectableRow(state, rowIndex) ? state->RowIDs[rowIndex] : 0;
        if (rowID != 0) ListCore::SelectionAdd(state->Selection, rowID);
        state->AnchorRowID = rowID;
        state->SelectedRowID = rowID;
    }

    static void TableViewSelectRange(State* state, i64 from, i64 to)
    {
        ListCore::SelectionClear(state->Selection);
        i64 lo = min(from, to);
        i64 hi = max(from, to);
        lo = max(0LL, lo);
        hi = min(hi, state->ItemCount - 1);
        for (i64 i = lo; i <= hi; ++i)
        {
            if (IsSelectableRow(state, i)) ListCore::SelectionAdd(state->Selection, state->RowIDs[i]);
        }
    }

    static void TableViewSelectAll(State* state)
    {
        TableViewClearSelectionState(state);
        for (i64 row = 0; row < state->ItemCount; row++)
        {
            if (IsSelectableRow(state, row))
            {
                ListCore::SelectionAdd(state->Selection, state->RowIDs[row]);
            }
        }
    }

    // Takes this frame's rows, then drops selected ids, the cursor and anchors that no longer name a selectable
    // row. Both steps are skipped while the rows and the selection state are unchanged.
    static void TableViewSyncRows(State* state, const u64* rowIDs, const u8* rowSelectable, i64 itemCount, SArena* scratch)
    {
        itemCount = max(itemCount, (i64)0);
        EnsureRowCapacity(state, itemCount);

        bool rewrite = itemCount != state->ItemCount;
        bool changed = rewrite || (rowIDs != nullptr) != state->HasRowIDs ||
            (rowSelectable != nullptr) != state->HasRowSelectable;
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

        state->ItemCount = itemCount;
        state->HasRowIDs = rowIDs != nullptr;
        state->HasRowSelectable = rowSelectable != nullptr;
        state->BuiltFirst = 0;
        state->BuiltEnd = 0;

        if (!changed && state->RowsChecked && state->CheckedRevision == ListCore::SelectionRevision(state->Selection) &&
            state->CheckedSelectedRowID == state->SelectedRowID && state->CheckedAnchorRowID == state->AnchorRowID &&
            state->CheckedDragAnchorRowID == state->DragAnchorRowID)
        {
            return;
        }

        ListCore::SelectionRetain(state->Selection, state->RowIDs, state->RowSelectable, itemCount, scratch);

        i64 selectedRow = FindRowIndex(state, state->SelectedRowID);
        if (selectedRow < 0 || !IsSelectableRow(state, selectedRow))
        {
            state->SelectedRowID = 0;
        }

        i64 anchorRow = FindRowIndex(state, state->AnchorRowID);
        if (anchorRow < 0 || !IsSelectableRow(state, anchorRow))
        {
            state->AnchorRowID = 0;
        }

        i64 dragAnchorRow = FindRowIndex(state, state->DragAnchorRowID);
        if (dragAnchorRow < 0 || !IsSelectableRow(state, dragAnchorRow))
        {
            state->DragAnchorRowID = 0;
            state->DragSelecting = false;
        }

        state->RowsChecked = true;
        state->CheckedRevision = ListCore::SelectionRevision(state->Selection);
        state->CheckedSelectedRowID = state->SelectedRowID;
        state->CheckedAnchorRowID = state->AnchorRowID;
        state->CheckedDragAnchorRowID = state->DragAnchorRowID;
    }


    static GridCore::Params MakeGridParams(const Params& params, Opt<ComponentSize> componentSize, Color opaqueBase)
    {
        GridCore::Params gridParams = {};
        gridParams.Columns = params.Columns;
        gridParams.ColumnCount = params.ColumnCount;
        gridParams.ColumnLayout = params.ColumnLayout;
        gridParams.FrozenColumnCount = params.FrozenColumnCount;
        gridParams.SortColumnIndex = params.SortColumnIndex;
        gridParams.SortDirection = params.SortDirection;
        gridParams.ColumnDividerThickness = params.ColumnDividerThickness;
        gridParams.ColumnDividerColor = params.ColumnDividerColor;
        gridParams.HeaderOptions = params.HeaderOptions;
        gridParams.ComponentSize = componentSize;
        gridParams.OpaqueBaseColor = opaqueBase;
        return gridParams;
    }

    static f32 HeaderShadowFade(const State* state)
    {
        if (!state->_FrameParams.ShowHeader) return 0.0f;
        return ListCore::StickyShadowFade(ListCore::ScrollPixels(state->Core, Direction::Vertical));
    }

    static void DrawHeaderShadow(Rect32 bounds, State* state)
    {
        f32 fade = HeaderShadowFade(state);
        if (fade <= 0.0f) return;

        i32 y1 = min(bounds.Top + (i32)Sp(ListCore::c_stickyShadowWidthDesign), bounds.Bottom);
        i32 xSplit = min(bounds.Left + (i32)GridCore::FrozenWidth(state->GridState), bounds.Right);

        ListCore::DrawStickyShadow({ xSplit, bounds.Top, bounds.Right, y1 }, fade, 90.0f);
        ListCore::DrawStickyShadow({ bounds.Left, bounds.Top, xSplit, y1 }, fade * (1.0f - GridCore::FrozenShadowFade(state->GridState)),
            90.0f);
    }

    // Overlays for the table body: column dividers, the frozen-column boundary
    // shadow and the sticky header's shadow. Drawn on the scroll-content
    // element's own foreground (not on a child), so they render in the element's
    // own coordinate space — unaffected by the scroll transform and spanning the
    // full viewport regardless of how many rows are present.
    struct BodyResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("tableViewport");
        struct Data { State* Table = nullptr; };
        static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
    };

    static void RenderBodyOverlays(Element* element)
    {
        auto* state = element->DataAs<BodyResult>().Table;
        if (!state) return;

        Rect32 bounds = element->Geometry.ContentRect;
        GridCore::DrawColumnDividers(bounds, state->GridState);
        GridCore::DrawFrozenBoundaryShadow(bounds, state->GridState, 0.0f);
        DrawHeaderShadow(bounds, state);
    }

    // ── Helpers for header and body emission ─────────────────────

    static bool HandleCoreEvent(ListCore::State* core, Event* event, void* context)
    {
        State* state = (State*)context;
        auto& params = state->_FrameParams;
        Element* scroll = ListCore::ScrollElement(core);

        bool canNavigate = scroll && scroll->State.IsKeyboardActive() && params.ItemCount > 0;
        if (!canNavigate || event->Kind != EventKind::Action) return false;

        if (event->Semantics.Kind == Input::Semantic::Navigate)
        {
            u64 previousSelectedID = state->SelectedRowID;
            Navigate(state, params.ItemCount, NavigateFromEvent(*event));
            if (state->SelectedRowID == previousSelectedID) return false;

            if (params.MultiSelect && (event->Modifiers & ::Input::Modifier::Shift) != 0)
            {
                if (state->AnchorRowID == 0) state->AnchorRowID = previousSelectedID;
                i64 anchor = FindRowIndex(state, state->AnchorRowID);
                i64 cursor = FindRowIndex(state, state->SelectedRowID);
                if (anchor >= 0 && cursor >= 0)
                {
                    TableViewSelectRange(state, anchor, cursor);
                }
            }
            else if (!params.MultiSelect || !::Input::HasMultiSelectModifier(event->Modifiers))
            {
                i64 cursor = FindRowIndex(state, state->SelectedRowID);
                if (cursor >= 0) TableViewSelectSingle(state, cursor);
            }
            return true;
        }

        if (event->Semantics.Kind == Input::Semantic::Edit && event->Semantics.Op == Input::EditOp::SelectAll && params.MultiSelect)
        {
            TableViewSelectAll(state);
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
                                                        .Horizontal()
                                                        .Overflow(Overflow::Hidden));
        BeginParent(&body);

        ElementOptions scrollOptions = ElementOptions{}
                                           .Width(SizeFill())
                                           .Height(fitHeight ? SizeFit() : SizeFill())
                                           .FlexGrow(fitHeight ? (u16)0 : (u16)1)
                                           .Vertical()
                                           .Overflow((fitHeight && !fixedColumns) ? Overflow::Hidden : Overflow::Scroll)
                                           .KeyboardActivatable(state->_FrameKeyboardFocusable)
                                           .SuppressKeyboardFocusRing(state->_FrameOuter->Behavior.SuppressKeyboardFocusRing)
                                           .Clickable();
        if (params.BodyPadding) scrollOptions.Layout.Padding = *params.BodyPadding;
        scrollOptions.Style.RenderForeground = RenderBodyOverlays;

        ListCore::Params coreParams = {};
        coreParams.ItemCount = params.ItemCount;
        coreParams.RowHeight = params.RowHeight;
        coreParams.DividerSpacing = params.DividerSpacing;
        coreParams.DividerThickness = params.DividerThickness;
        coreParams.DividerColor = params.DividerColor;
        coreParams.AlternatingRows = params.AlternatingRows;
        coreParams.RowSnap = params.RowSnap;

        ListCore::Options coreOptions = {};
        coreOptions.Type = &ElementTypeOf<BodyResult>;
        coreOptions.ScrollOptions = scrollOptions;
        if (fixedColumns) coreOptions.RowWidth = SizePixels(GridCore::RowWidthPixels(state->GridState));
        coreOptions.HandleEvent = HandleCoreEvent;
        coreOptions.EventContext = state;

        Element& scroll = ListCore::BeginBuild(S("__tv_scroll_content"), state->Core, coreParams, coreOptions);
        scroll.DataAs<BodyResult>().Table = state;

        state->_FrameCurrentRow = ListCore::FirstVisibleRow(state->Core);
        state->_FrameBodyStarted = true;

        if (state->DragSelecting && params.MultiSelect)
        {
            if (!scroll.State.IsKeyboardActive() || !IsMouseButtonDown(MouseButton::Left))
            {
                state->DragSelecting = false;
            }
            else
            {
                f32 viewportHeight = ListCore::ViewportExtent(state->Core, Direction::Vertical);
                Point32 mouseScreen = GetMousePosition();
                f32 mouseRelY = (f32)(mouseScreen.Y - scroll.Geometry.ContentRect.Top);
                i64 hoverRow = max(0LL, ListCore::RowIndexAtViewportY(state->Core, mouseRelY));
                hoverRow = max(0LL, min(hoverRow, params.ItemCount - 1));

                i64 dragAnchor = FindRowIndex(state, state->DragAnchorRowID);
                u64 hoverRowID = IsSelectableRow(state, hoverRow)
                    ? state->RowIDs[hoverRow]
                    : 0;
                if (hoverRowID != state->DragAnchorRowID)
                {
                    if (dragAnchor >= 0)
                    {
                        TableViewSelectRange(state, dragAnchor, hoverRow);
                    }
                    if (hoverRowID != 0) state->SelectedRowID = hoverRowID;
                }
                else if (dragAnchor >= 0)
                {
                    TableViewSelectSingle(state, dragAnchor);
                }

                f32 edgeZone = ListCore::RowHeight(state->Core);
                if (mouseRelY < edgeZone)
                {
                    ListCore::ScrollBy(state->Core, Direction::Vertical, -(f32)Sp(c_scrollStepDesign), true);
                }
                else if (mouseRelY > viewportHeight - edgeZone)
                {
                    ListCore::ScrollBy(state->Core, Direction::Vertical, (f32)Sp(c_scrollStepDesign), true);
                }
            }
        }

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
            MergeElementOptions(static_cast<const ElementOptions&>(options), ListCore::SurfaceDefaults(Direction::Vertical));
        // Force structural properties that must not be overridden by the caller.
        outerOpts.Layout.Direction = Direction::Vertical;
        outerOpts.Layout.Overflow = Overflow::Hidden;
        outerOpts.Behavior.MouseClickable = true;

        Element& outer = MakeElement<Result>(id, outerOpts);
        BeginParent(&outer);

        TableViewSyncRows(state, params.RowIDs, params.RowSelectable, params.ItemCount, frameArena);
        state->FitHeight = (outer.Layout.Height.Kind == SizeKind::Fit);

        f32 outerWidth = (f32)(outer.Geometry.ContentRect.Right - outer.Geometry.ContentRect.Left);
        Color opaqueBase = ListCore::OpaqueRowColor(outer.Style.BackgroundColor, params.AlternatingRows, 0);
        GridCore::BeginFrame(state->GridState, state->Core, MakeGridParams(params, options._Size, opaqueBase), outerWidth);

        state->_FrameParams = params;
        if (state->_FrameParams.RowHeight <= 0.0f)
        {
            state->_FrameParams.RowHeight = DefaultRowHeight(EffectiveComponentSize(options._Size));
        }
        // Copy the Columns array to the frame arena so it survives past the
        // caller's stack frame (header/body helpers read it during the frame).
        if (params.ColumnCount > 0)
        {
            auto* columnsCopy = (Column*)SArena_Alloc(frameArena, sizeof(Column) * params.ColumnCount, alignof(Column));
            memcpy(columnsCopy, params.Columns, sizeof(Column) * params.ColumnCount);
            state->_FrameParams.Columns = columnsCopy;
        }
        state->_FrameOuter = &outer;
        state->_FrameCurrentColumn = -1;
        state->_FrameBodyStarted = false;

        if (params.CustomHeader)
        {
            // Caller will use BeginHeader/Cell/End, then rows, then End.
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

        // Rows without Params::RowIDs record their ids here for navigation and range selection this frame.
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

        bool isSelectable = IsSelectableRow(state, rowIndex);
        bool isCursor = isSelectable && rowID == state->SelectedRowID;

        bool isSelected = state->_FrameParams.MultiSelect && isSelectable &&
            ListCore::SelectionContains(state->Selection, rowID);

        ElementOptions defaults = {};
        defaults.Style.CornerRadius = state->_FrameOuter->Style.CornerRadius;
        if (isCursor || isSelected)
        {
            defaults.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Selection);
            defaults.Behavior.Selected = true;
        }

        ElementOptions merged = MergeElementOptions(options, defaults);
        merged.Layout.Width =
            GridCore::FixedColumns(state->GridState) ? SizePixels(GridCore::RowWidthPixels(state->GridState)) : SizeFill();
        merged.Layout.Height = SizePixels((u16)ListCore::RowHeight(state->Core));
        merged.Layout.Direction = Direction::Horizontal;
        merged.Layout.AlignItems = AlignItems::Stretch;
        merged.Behavior.Hoverable = isSelectable;
        merged.Behavior.MouseClickable = true;

        // Pinned cells cover the scrolling ones, so they need a fully opaque
        // backdrop. Selection/cursor colours are translucent by design, so
        // compose them over the row's opaque base rather than using them directly.
        if (GridCore::FrozenCount(state->GridState) > 0)
        {
            Color rowBase =
                ListCore::OpaqueRowColor(state->_FrameOuter->Style.BackgroundColor, state->_FrameParams.AlternatingRows, rowIndex);
            state->_FrameRowBackground = ListCore::CompositeOver(rowBase, merged.Style.BackgroundColor.Or(Color{}));
        }

        Element& row = MakeElement<Collections::RowResult>(KeyedID(S("__row"), rowID), merged);
        row.DataAs<Collections::RowResult>() = { rowID, rowIndex, isCursor || isSelected };
        BeginParent(&row);

        // Pinned cells are absolutely positioned, so they leave the flow — this
        // spacer keeps the scrolling cells starting past the frozen region.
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

        bool isSelectable = IsSelectableRow(state, rowIndex);
        if (result.Activated() && isSelectable)
        {
            u64 rowID = (rowIndex >= 0 && rowIndex < state->ItemCount) ? state->RowIDs[rowIndex] : 0;

            if (state->_FrameParams.MultiSelect)
            {
                u16 mods = result.Modifiers;
                if (::Input::HasMultiSelectModifier(mods))
                {
                    // The platform selection modifier toggles one row.
                    if (rowID != 0) ListCore::SelectionToggle(state->Selection, rowID);
                    state->AnchorRowID = rowID;
                    state->SelectedRowID = rowID;
                }
                else if ((mods & ::Input::Modifier::Shift) != 0)
                {
                    // Shift+Click: range select from anchor
                    if (state->AnchorRowID == 0) state->AnchorRowID = rowID;
                    i64 anchorPos = FindRowIndex(state, state->AnchorRowID);
                    if (anchorPos >= 0)
                    {
                        TableViewSelectRange(state, anchorPos, rowIndex);
                    }
                    else
                    {
                        TableViewSelectSingle(state, rowIndex);
                    }
                    state->SelectedRowID = rowID;
                }
                else
                {
                    // Plain click: select single
                    TableViewSelectSingle(state, rowIndex);
                }
            }
            else
            {
                state->SelectedRowID = rowID;
            }
        }

        // Start drag-to-select on mouse down (not click/release)
        if (result.Activating() && isSelectable && state->_FrameParams.MultiSelect
            && !::Input::HasMultiSelectModifier(result.Modifiers)
            && (result.Modifiers & ::Input::Modifier::Shift) == 0)
        {
            u64 rowID = (rowIndex >= 0 && rowIndex < state->ItemCount) ? state->RowIDs[rowIndex] : 0;
            state->DragSelecting = true;
            state->DragAnchorRowID = rowID;
            state->AnchorRowID = rowID;
        }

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

        // Clear selection on Escape (surfaced as contentResult.Cancelled) or on a plain
        // left-click on empty space around the rows (contentResult.Activated() fires only when
        // no row was hit). Acts only when something is selected.
        if (state->SelectedRowID != 0 || ListCore::SelectionCount(state->Selection) > 0)
        {
            bool plainEmptyClick = coreResult.Activated() && !::Input::HasMultiSelectModifier(coreResult.Modifiers)
                                   && (coreResult.Modifiers & ::Input::Modifier::Shift) == 0;
            if (coreResult.Cancelled || plainEmptyClick)
            {
                TableViewClearAll(state);
            }
        }

        GridCore::SetViewportWidth(state->GridState, ListCore::ViewportExtent(state->Core, Direction::Horizontal));

        // Close body wrapper
        EndParent();

        // Close outer
        EndParent();
        ResultFromElement(state->_FrameOuter);

        state->_FrameOuter->DataAs<Result>() = { state->_FrameParams.ItemCount, FirstVisibleRow(state), LastVisibleRow(state),
            state->SelectedRowID, SelectionCount(state) };
        return MakeResult<Result>(coreResult, state->_FrameOuter);
    }

    // ── Custom header API ───────────────────────────────────────────

    Element& BeginHeader(State* state) { return GridCore::BeginHeader(state->GridState); }

    ElementResult EndHeader(State* state)
    {
        ElementResult result = GridCore::EndHeader(state->GridState);
        if (GridCore::FixedColumns(state->GridState))
        {
            ListCore::ScrollBy(state->Core, Direction::Vertical, result.ScrollY, true);
            ListCore::ScrollBy(state->Core, Direction::Horizontal, result.ScrollX, true);
        }

        // Start body after the single canonical header lifecycle completes.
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
