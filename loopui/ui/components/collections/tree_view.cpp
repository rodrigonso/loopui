#include "loopui/pch.h"
#include "loopui/ui/components/collections/tree_view.h"
#include "loopui/ui/components/collections/tree_internals.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/collections/grid_core.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/scrollbar.h"

namespace UI::TreeView
{
    struct State
    {
        ListCore::State* Core = nullptr;
        ListCore::Selection* Selection = nullptr;
        GridCore::State* GridState = nullptr;
        ExpandMap ExpandState;

        u64 CursorNodeID = 0;
        u64 AnchorNodeID = 0;
        u64 DragAnchorNodeID = 0;
        u8 DragSelecting : 1 = false;
        // The last node the user opened or closed since EndBuild last reported one.
        u64 ToggledNodeID = 0;
        u8 ToggledExpanded : 1 = false;
        // A node RevealNode asked to scroll into view, for this many more builds until it is built.
        u64 RevealNodeID = 0;
        u8 RevealBuilds = 0;

        Element* _FrameOuter = nullptr;
        Params _FrameParams = {};
        i64 _FrameCurrentRow = -1;
        i32 _FrameCurrentColumn = -1;
        u8 _FrameBodyStarted : 1 = false;
        u8 _FrameBodyWrapped : 1 = false;
        u8 _FocusRequested : 1 = false;
        Padding _FrameTreePadding = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        u8 _FrameKeyboardFocusable : 1 = true;
        u8 _FrameChevronClicked : 1 = false;
        u16 _FrameChevronModifiers = 0;

        // Holds only the flattened rows, which stay valid until the next build (SelectAll reads them between builds).
        SArena RowArena = {};
        VisibleRow* _FrameVisibleRows = nullptr;
        i64 _FrameVisibleRowCount = 0;
        // What the rows were flattened from, when the caller gave a NodesRevision.
        const Node* FlattenedNodes = nullptr;
        i64 FlattenedNodeCount = 0;
        u64 FlattenedNodesRevision = 0;
        u32 FlattenedExpansion = 0;
        u8 FlattenedForceExpanded : 1 = false;
        f32 _FrameIndentWidth = 0.0f;
        f32 _FrameChevronWidth = 0.0f;
    };

    static const VisibleRow* VisibleRowAt(const State* state, i64 index)
    {
        if (!state || index < 0 || index >= state->_FrameVisibleRowCount) return nullptr;
        return &state->_FrameVisibleRows[index];
    }

    // A toggle by the user, which EndBuild reports; SetExpanded and the like are the app's own.
    static void Toggle(State* state, u64 nodeID, bool expanded)
    {
        ExpandMapSet(&state->ExpandState, nodeID, expanded);
        state->ToggledNodeID = nodeID;
        state->ToggledExpanded = expanded;
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushStruct(arena, State);
        *state = {};
        state->Core = ListCore::MakeState(arena);
        state->Selection = ListCore::MakeSelection(arena);
        state->GridState = GridCore::MakeState(arena);
        ExpandMapInit(&state->ExpandState, arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        ListCore::ReleaseState(state->Core);
        ListCore::ReleaseSelection(state->Selection);
        GridCore::ReleaseState(state->GridState);
        ExpandMapRelease(&state->ExpandState);
        if (state->RowArena.Base) SArena_Release(&state->RowArena);
        state->_FrameVisibleRows = nullptr;
        state->_FrameVisibleRowCount = 0;
        state->FlattenedNodesRevision = 0;
    }

    u64 GetCursorNodeID(const State* state) { return state ? state->CursorNodeID : 0; }

    void SetCursorNodeID(State* state, u64 nodeID)
    {
        if (state) state->CursorNodeID = nodeID;
    }

    bool IsSelected(const State* state, u64 nodeID)
    {
        if (!state || nodeID == 0) return false;
        return ListCore::SelectionContains(state->Selection, nodeID);
    }

    void SelectOnlyNode(State* state, u64 nodeID)
    {
        if (!state) return;
        ListCore::SelectionClear(state->Selection);
        state->DragAnchorNodeID = 0;
        state->DragSelecting = false;
        state->CursorNodeID = nodeID;
        state->AnchorNodeID = nodeID;
        if (nodeID != 0) ListCore::SelectionAdd(state->Selection, nodeID);
    }

    void RequestFocus(State* state)
    {
        if (state) state->_FocusRequested = true;
    }

    i64 SelectionCount(const State* state) { return state ? (i64)ListCore::SelectionCount(state->Selection) : 0; }

    void ClearSelection(State* state)
    {
        if (!state) return;
        ListCore::SelectionClear(state->Selection);
        state->CursorNodeID = 0;
        state->AnchorNodeID = 0;
        state->DragAnchorNodeID = 0;
        state->DragSelecting = false;
    }

    void SelectAll(State* state)
    {
        if (!state) return;
        ListCore::SelectionClear(state->Selection);
        state->DragAnchorNodeID = 0;
        state->DragSelecting = false;
        bool cursorVisible = false;
        for (i64 i = 0; i < state->_FrameVisibleRowCount; ++i)
        {
            cursorVisible = cursorVisible || state->_FrameVisibleRows[i].NodeID == state->CursorNodeID;
            ListCore::SelectionAdd(state->Selection, state->_FrameVisibleRows[i].NodeID);
        }
        if (state->_FrameVisibleRowCount > 0 && !cursorVisible)
        {
            state->CursorNodeID = state->_FrameVisibleRows[0].NodeID;
        }
        state->AnchorNodeID = state->CursorNodeID;
    }

    bool IsExpanded(const State* state, u64 nodeID)
    {
        if (!state) return false;
        return ExpandMapGet(&state->ExpandState, nodeID);
    }

    void SetExpanded(State* state, u64 nodeID, bool expanded)
    {
        if (state) ExpandMapSet(&state->ExpandState, nodeID, expanded);
    }

    void SetSubtreesExpanded(State* state, const Node* nodes, i64 nodeCount, const u64* rootIDs, i64 rootCount, bool expanded)
    {
        if (!state) return;
        ExpandMapSetSubtrees(&state->ExpandState, nodes, nodeCount, rootIDs, rootCount, expanded);
    }

    void ExpandAll(State* state)
    {
        if (state) ExpandMapSetAll(&state->ExpandState, true);
    }

    void CollapseAll(State* state)
    {
        if (state) ExpandMapSetAll(&state->ExpandState, false);
    }

    u32 ExpansionRevision(const State* state) { return state ? state->ExpandState.Revision : 0; }

    i64 FirstVisibleRow(const State* state) { return state ? ListCore::FirstVisibleRow(state->Core) : 0; }

    i64 LastVisibleRow(const State* state) { return state ? ListCore::LastVisibleRow(state->Core) : 0; }

    f32 RowHeight(const State* state) { return state ? ListCore::RowHeight(state->Core) : 0.0f; }

    f32 DefaultRowHeight(ComponentSize size) { return ComputeControlHeight(size); }

    u8 RowIndentLevel(const State* state, i64 visibleRow)
    {
        const VisibleRow* row = VisibleRowAt(state, visibleRow);
        return row ? row->IndentLevel : 0;
    }

    bool RowIsExpanded(const State* state, i64 visibleRow)
    {
        const VisibleRow* row = VisibleRowAt(state, visibleRow);
        return row && row->IsExpanded;
    }

    bool RowHasChildren(const State* state, i64 visibleRow)
    {
        const VisibleRow* row = VisibleRowAt(state, visibleRow);
        return row && row->HasChildren;
    }

    u64 RowNodeID(const State* state, i64 visibleRow)
    {
        const VisibleRow* row = VisibleRowAt(state, visibleRow);
        return row ? row->NodeID : 0;
    }

    i64 RowNodeIndex(const State* state, i64 visibleRow)
    {
        const VisibleRow* row = VisibleRowAt(state, visibleRow);
        return row ? row->OriginalIndex : -1;
    }

    bool SortChanged(const State* state) { return state ? GridCore::SortChanged(state->GridState) : false; }

    i32 SortClickedColumn(const State* state) { return state ? GridCore::SortClickedColumn(state->GridState) : -1; }

    SortDirection SortClickedDirection(const State* state)
    {
        return state ? GridCore::SortClickedDirection(state->GridState) : SortDirection::None;
    }

    bool HeaderRightClicked(const State* state) { return state ? GridCore::HeaderRightClicked(state->GridState) : false; }

    namespace
    {
        static GridCore::Params MakeGridParams(const Params& params, ComponentSize componentSize)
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
            gridParams.OpaqueBaseColor = Theme::GetColor(Theme::ColorToken::Background);
            return gridParams;
        }

        i64 FindVisibleIndexForNodeID(const State* state, u64 nodeID)
        {
            for (i64 i = 0; i < state->_FrameVisibleRowCount; ++i)
            {
                if (state->_FrameVisibleRows[i].NodeID == nodeID) return i;
            }
            return -1;
        }

        i64 FindNodeIndexForID(const Params& params, u64 nodeID)
        {
            for (i64 i = 0; i < params.NodeCount; ++i)
            {
                if (params.Nodes[i].ID == nodeID) return i;
            }
            return -1;
        }

        i64 ResolveCursorIndex(const State* state, const Params& params)
        {
            i64 cursor = FindVisibleIndexForNodeID(state, state->CursorNodeID);
            if (cursor >= 0) return cursor;

            i64 nodeIndex = FindNodeIndexForID(params, state->CursorNodeID);
            for (i64 hops = 0; nodeIndex >= 0 && hops < params.NodeCount; ++hops)
            {
                const u64 parentID = params.Nodes[nodeIndex].ParentID;
                if (parentID == 0) break;

                cursor = FindVisibleIndexForNodeID(state, parentID);
                if (cursor >= 0) return cursor;
                nodeIndex = FindNodeIndexForID(params, parentID);
            }
            return 0;
        }

        void TreeViewNavigate(State* state, const Input::NavigateInfo& nav)
        {
            if (!state || state->_FrameVisibleRowCount <= 0) return;
            if (!nav.Valid) return;

            const Params& params = state->_FrameParams;
            i64 visibleCount = state->_FrameVisibleRowCount;
            i64 cursor = ResolveCursorIndex(state, params);
            bool moved = false;

            if (nav.DeltaX != 0 && nav.DeltaUnit == Input::Unit::Char)
            {
                if (cursor >= 0 && cursor < visibleCount)
                {
                    const VisibleRow& row = state->_FrameVisibleRows[cursor];
                    if (nav.DeltaX > 0)
                    {
                        if (row.HasChildren && !row.IsExpanded)
                        {
                            Toggle(state, row.NodeID, true);
                        }
                        else if (row.HasChildren && row.IsExpanded)
                        {
                            if (cursor + 1 < visibleCount)
                            {
                                cursor = cursor + 1;
                                moved = true;
                            }
                        }
                    }
                    else
                    {
                        if (row.HasChildren && row.IsExpanded)
                        {
                            Toggle(state, row.NodeID, false);
                        }
                        else
                        {
                            i64 nodeOrigIdx = row.OriginalIndex;
                            u64 parentID = params.Nodes[nodeOrigIdx].ParentID;
                            if (parentID != 0)
                            {
                                i64 parentVisIdx = FindVisibleIndexForNodeID(state, parentID);
                                if (parentVisIdx >= 0)
                                {
                                    cursor = parentVisIdx;
                                    moved = true;
                                }
                            }
                        }
                    }
                }
            }
            else
            {
                moved = ListCore::Navigate(state->Core, visibleCount, nav, &cursor);
            }

            if (!moved) return;
            state->CursorNodeID = state->_FrameVisibleRows[cursor].NodeID;
            ListCore::EnsureRowVisible(state->Core, cursor);
        }

        void SelectSingle(State* state, i64 visibleIndex)
        {
            const u64 nodeID = RowNodeID(state, visibleIndex);
            ListCore::SelectionClear(state->Selection);
            state->CursorNodeID = nodeID;
            state->AnchorNodeID = nodeID;
            if (nodeID != 0) ListCore::SelectionAdd(state->Selection, nodeID);
        }

        void SelectRange(State* state, i64 from, i64 to)
        {
            i64 lo = min(from, to);
            i64 hi = max(from, to);
            lo = max(0LL, lo);
            hi = min(hi, state->_FrameVisibleRowCount - 1);
            ListCore::SelectionClear(state->Selection);
            for (i64 i = lo; i <= hi; ++i)
            {
                ListCore::SelectionAdd(state->Selection, state->_FrameVisibleRows[i].NodeID);
            }
        }

        bool HandleCoreEvent(ListCore::State* core, Event* event, void* context)
        {
            State* state = (State*)context;
            Element* scroll = ListCore::ScrollElement(core);

            bool canNavigate = scroll && scroll->State.IsKeyboardActive() && state->_FrameVisibleRowCount > 0;
            if (!canNavigate) return false;

            const bool subtreeKey = event->Kind == EventKind::Key && event->Modifiers == ::Input::Modifier::Alt
                                    && (event->Key == ::Input::Keys::ArrowRight || event->Key == ::Input::Keys::ArrowLeft);
            if (subtreeKey)
            {
                if (event->KeyPhase != ::Input::KeyPhase::Release)
                {
                    const i64 cursor = ResolveCursorIndex(state, state->_FrameParams);
                    if (cursor >= 0 && cursor < state->_FrameVisibleRowCount)
                    {
                        const VisibleRow& row = state->_FrameVisibleRows[cursor];
                        ExpandMapSetSubtrees(&state->ExpandState, state->_FrameParams.Nodes, state->_FrameParams.NodeCount, &row.NodeID, 1,
                            event->Key == ::Input::Keys::ArrowRight);
                    }
                }
                return true;
            }

            if (event->Kind != EventKind::Action) return false;

            if (event->Semantics.Kind == Input::Semantic::Navigate)
            {
                u64 previousCursor = state->CursorNodeID;
                i64 previousIndex = FindVisibleIndexForNodeID(state, previousCursor);
                TreeViewNavigate(state, NavigateFromEvent(*event));

                if (state->CursorNodeID != previousCursor)
                {
                    if (state->_FrameParams.MultiSelect && (event->Modifiers & ::Input::Modifier::Shift) != 0)
                    {
                        i64 anchorIndex = FindVisibleIndexForNodeID(state, state->AnchorNodeID);
                        if (anchorIndex < 0) anchorIndex = previousIndex;
                        SelectRange(state, anchorIndex, FindVisibleIndexForNodeID(state, state->CursorNodeID));
                    }
                    else if (!state->_FrameParams.MultiSelect || !::Input::HasMultiSelectModifier(event->Modifiers))
                    {
                        SelectSingle(state, FindVisibleIndexForNodeID(state, state->CursorNodeID));
                    }
                    return true;
                }

                return event->Semantics.DeltaX != 0 && event->Semantics.DeltaUnit == Input::Unit::Char;
            }

            if (event->Semantics.Kind == Input::Semantic::Edit && event->Semantics.Op == Input::EditOp::SelectAll
                && state->_FrameParams.MultiSelect)
            {
                SelectAll(state);
                return true;
            }

            return false;
        }
    }

    void Navigate(State* state, const Input::NavigateInfo& nav) { TreeViewNavigate(state, nav); }

    void RevealNode(State* state, u64 nodeID, bool select)
    {
        if (!state || nodeID == 0) return;
        const Params& params = state->_FrameParams;
        const i64 index = FindNodeIndexForID(params, nodeID);
        for (u64 parentID = index >= 0 ? params.Nodes[index].ParentID : 0; parentID != 0;)
        {
            ExpandMapSet(&state->ExpandState, parentID, true);
            const i64 parent = FindNodeIndexForID(params, parentID);
            parentID = parent >= 0 ? params.Nodes[parent].ParentID : 0;
        }
        if (select) SelectOnlyNode(state, nodeID);
        else state->CursorNodeID = nodeID;
        // A few builds: nodes the app gives lazily arrive once it sees the parents open.
        state->RevealNodeID = nodeID;
        state->RevealBuilds = 3;
        Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    static void RevealPending(ListCore::State* core, void* context)
    {
        State* state = (State*)context;
        if (state->RevealNodeID == 0) return;
        const i64 row = FindVisibleIndexForNodeID(state, state->RevealNodeID);
        if (row >= 0 && ListCore::ViewportExtent(core, FlexDirection::Column) > 0.0f)
        {
            ListCore::EnsureRowVisible(core, row);
            state->RevealNodeID = 0;
            return;
        }
        if (--state->RevealBuilds == 0) state->RevealNodeID = 0;
        else Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    static constexpr u16 c_scrollStepDesign = 15;

    static void EmitTreeBody(State* state)
    {
        if (state->_FrameBodyStarted) return;
        const Params& params = state->_FrameParams;
        bool hasColumns = params.ColumnCount > 0;
        bool fixedColumns = hasColumns && GridCore::FixedColumns(state->GridState);

        if (hasColumns)
        {
            Element& body = MakeElement(S("__tree_body"),
                ElementOptions{}.Width(SizeFill()).Height(SizeFill()).FlexGrow(1).Row().Overflow(Overflow::Hidden));
            BeginParent(&body);
            state->_FrameBodyWrapped = true;
        }

        ListCore::Params coreParams = {};
        coreParams.ItemCount = state->_FrameVisibleRowCount;
        coreParams.RowHeight = params.RowHeight;
        coreParams.DividerSpacing = params.DividerSpacing;
        coreParams.DividerThickness = params.DividerThickness;
        coreParams.DividerColor = params.DividerColor;
        coreParams.AlternatingRows = params.AlternatingRows;
        coreParams.RowSnap = params.RowSnap;

        ListCore::Options coreOptions = {};
        coreOptions.ScrollOptions =
            ElementOptions{}
                .Width(SizeFill())
                .Height(SizeFill())
                .FlexGrow(1)
                .Column()
                .Overflow(Overflow::Scroll)
                .KeyboardActivatable(state->_FrameKeyboardFocusable)
                .SuppressKeyboardFocusRing(state->_FrameOuter && state->_FrameOuter->Behavior.SuppressKeyboardFocusRing)
                .Clickable();
        if (!hasColumns) coreOptions.ScrollOptions.Layout.Padding = state->_FrameTreePadding;
        if (params.BodyPadding) coreOptions.ScrollOptions.Layout.Padding = *params.BodyPadding;
        if (hasColumns)
        {
            coreOptions.ScrollOptions.Style.RenderForeground = GridCore::RenderBodyColumnOverlays;
            coreOptions.Type = &ElementTypeOf<GridCore::OverlayResult>;
        }
        if (fixedColumns)
        {
            coreOptions.RowWidth = SizePixels(GridCore::RowWidthPixels(state->GridState));
        }
        coreOptions.HandleEvent = HandleCoreEvent;
        coreOptions.EventContext = state;
        coreOptions.BeforeResolve = RevealPending;
        coreOptions.BeforeResolveContext = state;

        Element& scroll = ListCore::BeginBuild(S("__tv_scroll_content"), state->Core, coreParams, coreOptions);
        if (hasColumns) scroll.DataAs<GridCore::OverlayResult>().Grid = state->GridState;
        state->_FrameCurrentRow = ListCore::FirstVisibleRow(state->Core);
        state->_FrameBodyStarted = true;

        if (state->DragSelecting && params.MultiSelect)
        {
            if (!scroll.State.IsKeyboardActive() || !IsMouseButtonDown(MouseButton::Left))
            {
                state->DragSelecting = false;
            }
            else if (state->_FrameVisibleRowCount > 0)
            {
                const f32 viewportHeight = ListCore::ViewportExtent(state->Core, FlexDirection::Column);
                const Point32 mouse = GetMousePosition();
                const f32 mouseY = (f32)(mouse.Y - scroll.Geometry.ContentRect.Top);
                i64 hoverRow = max(0LL, ListCore::RowIndexAtViewportY(state->Core, mouseY));
                hoverRow = min(hoverRow, state->_FrameVisibleRowCount - 1);

                const i64 anchorRow = FindVisibleIndexForNodeID(state, state->DragAnchorNodeID);
                const u64 hoverNodeID = RowNodeID(state, hoverRow);
                if (hoverNodeID != state->DragAnchorNodeID)
                {
                    if (anchorRow >= 0) SelectRange(state, anchorRow, hoverRow);
                    state->CursorNodeID = hoverNodeID;
                }
                else if (anchorRow >= 0)
                {
                    SelectSingle(state, anchorRow);
                }

                const f32 edgeZone = ListCore::RowHeight(state->Core);
                if (mouseY < edgeZone)
                {
                    ListCore::ScrollBy(state->Core, FlexDirection::Column, -(f32)Sp(c_scrollStepDesign), true);
                }
                else if (mouseY > viewportHeight - edgeZone)
                {
                    ListCore::ScrollBy(state->Core, FlexDirection::Column, (f32)Sp(c_scrollStepDesign), true);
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
        bool hasColumns = params.ColumnCount > 0;
        ComponentSize treeSize = EffectiveComponentSize(static_cast<const ElementOptions&>(options)._Size);
        Padding treePadding = static_cast<const ElementOptions&>(options).Layout.Padding.Or(Padding(CollectionSurfaceInset(treeSize)));

        ElementOptions outerOpts = MergeElementOptions(static_cast<const ElementOptions&>(options),
            ListCore::SurfaceDefaults(hasColumns ? FlexDirection::Column : FlexDirection::Row));
        if (hasColumns)
        {
            outerOpts.Layout.Direction = FlexDirection::Column;
            outerOpts.Layout.Overflow = Overflow::Hidden;
            outerOpts.Layout.Padding = treePadding;
        }
        outerOpts.Behavior.MouseClickable = true;

        Element& outer = MakeElement<Result>(id, outerOpts);
        BeginParent(&outer);

        state->_FrameParams = params;
        if (state->_FrameParams.RowHeight <= 0.0f) state->_FrameParams.RowHeight = DefaultRowHeight(treeSize);
        state->_FrameOuter = &outer;
        state->_FrameBodyStarted = false;
        state->_FrameBodyWrapped = false;

        f32 indentWidth = params.IndentWidth;
        if (indentWidth <= 0.0f) indentWidth = (f32)Theme::Sp(Theme::Spacing::S);
        state->_FrameIndentWidth = indentWidth;
        state->_FrameChevronWidth = (f32)Theme::Sp(Theme::Spacing::L);

        SArena* frameArena = GetArena();
        const bool unchanged = params.NodesRevision != 0 && params.NodesRevision == state->FlattenedNodesRevision
            && params.Nodes == state->FlattenedNodes && params.NodeCount == state->FlattenedNodeCount
            && state->ExpandState.Revision == state->FlattenedExpansion && params.ForceExpanded == state->FlattenedForceExpanded;
        if (!unchanged)
        {
            const size_t rowBytes = (size_t)((max(0LL, params.NodeCount) + 1023) / 1024 * 1024) * sizeof(VisibleRow);
            if (state->RowArena.Reserved < rowBytes)
            {
                SArena_Release(&state->RowArena);
                const size_t reserve = rowBytes + ((size_t)64 << 10);
                state->RowArena = SArena_MakeWithReserve(reserve > ((size_t)1 << 20) ? reserve : ((size_t)1 << 20));
            }
            else
            {
                SArena_Reset(&state->RowArena);
            }
            state->_FrameVisibleRowCount = FlattenTree(
                &state->RowArena, frameArena, params.Nodes, params.NodeCount, &state->ExpandState, &state->_FrameVisibleRows, params.ForceExpanded);
            state->FlattenedNodes = params.Nodes;
            state->FlattenedNodeCount = params.NodeCount;
            state->FlattenedNodesRevision = params.NodesRevision;
            state->FlattenedExpansion = state->ExpandState.Revision;
            state->FlattenedForceExpanded = params.ForceExpanded;
        }

        if (!hasColumns) outer.Layout.Padding = Padding{};

        state->_FrameTreePadding = hasColumns ? Padding{} : treePadding;
        state->_FrameSize = treeSize;
        state->_FrameKeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
        if (hasColumns)
        {
            f32 outerWidth = (f32)(outer.Geometry.ContentRect.Right - outer.Geometry.ContentRect.Left);
            GridCore::BeginFrame(state->GridState, state->Core, MakeGridParams(params, treeSize), outerWidth);

            if (params.CustomHeader)
            {
                return outer;
            }
            if (params.ShowHeader)
            {
                GridCore::EmitDefaultHeader(state->GridState);
            }
        }

        EmitTreeBody(state);

        return outer;
    }

    static void EmitIndentAndChevron(State* state, const VisibleRow& vr, f32 rowHeight, u16 rowCR)
    {
        state->_FrameChevronClicked = false;
        state->_FrameChevronModifiers = 0;

        f32 indent = (f32)vr.IndentLevel * state->_FrameIndentWidth;

        if (!state->_FrameParams.ShowExpandIcons)
        {
            if (indent > 0.0f) MakeElement(S("__tv_indent"), ElementOptions{}.Width(SizePixels((u16)indent)));
            return;
        }

        f32 chevronWidth = state->_FrameChevronWidth;

        if (indent > 0.0f) MakeElement(S("__tv_indent"), ElementOptions{}.Width(SizePixels((u16)indent)));

        if (vr.HasChildren)
        {
            IconId chevronIcon = vr.IsExpanded ? IconId::ChevronDown : IconId::ChevronRight;

            ElementResult chevron = IconButton(S("__tv_chevron"), chevronIcon,
                ButtonOptions{}
                    .Ghost()
                    .SuppressInteractionOverlays()
                    .KeyboardFocusable(false)
                    .Width(SizePixels((u16)chevronWidth))
                    .Height(SizeFill())
                    .Padding(Padding(0))
                    .Border(Border(0))
                    .BorderRadius(BorderRadius(ClampCornerRadius(rowCR, chevronWidth, rowHeight)))
                    .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                    .FontSize(Em(Theme::Type::Caption)));

            state->_FrameChevronClicked = chevron.Activated();
            if (state->_FrameChevronClicked)
            {
                state->_FrameChevronModifiers = chevron.Modifiers;
            }
        }
        else
        {
            MakeElement(S("__tv_leaf_spacer"), ElementOptions{}.Width(SizePixels((u16)chevronWidth)));
        }

        u16 gap = ComponentGap(state->_FrameSize);
        if (gap > 0) MakeElement(S("__tv_chevron_gap"), ElementOptions{}.Width(SizePixels(gap)));
    }

    Element& BeginRow(State* state, const ElementOptions& options)
    {
        i64 visibleIndex = state->_FrameCurrentRow;
        const VisibleRow* visibleRow = VisibleRowAt(state, visibleIndex);
        bool isCursor = visibleRow && visibleRow->NodeID == state->CursorNodeID;
        bool isSelected = visibleRow && ListCore::SelectionContains(state->Selection, visibleRow->NodeID);

        state->_FrameChevronClicked = false;
        state->_FrameChevronModifiers = 0;

        f32 rowHeight = ListCore::RowHeight(state->Core);
        u16 rowCR = CornerRadiusForHeight(rowHeight);

        ElementOptions defaults = {};
        defaults.Layout.Width = SizeFill();
        defaults.Layout.Padding = CollectionRowPadding();
        defaults.Layout.Direction = FlexDirection::Row;
        defaults.Layout.AlignItems = AlignItems::Center;
        defaults.Style.BorderRadius = state->_FrameOuter ? state->_FrameOuter->Style.BorderRadius : BorderRadius(rowCR);

        if (isCursor || isSelected)
        {
            defaults.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Selection);
            defaults.Behavior.Selected = true;
        }

        ElementOptions merged = MergeElementOptions(options, defaults);

        merged.Layout.Height = SizePixels((u16)max(0.0f, rowHeight));
        if (state->_FrameParams.ColumnCount > 0)
        {
            merged.Layout.Width =
                GridCore::FixedColumns(state->GridState) ? SizePixels(GridCore::RowWidthPixels(state->GridState)) : SizeFill();
            merged.Layout.Padding = Padding{};
            merged.Layout.Direction = FlexDirection::Row;
            merged.Layout.AlignItems = AlignItems::Stretch;
        }

        merged.Behavior.Hoverable = true;
        merged.Behavior.MouseClickable = true;

        S_FAIL_IF(!visibleRow, S("Tree row must have a model key"));
        Element& row = MakeElement<Collections::RowResult>(KeyedID(S("__row"), visibleRow->NodeID), merged);
        row.DataAs<Collections::RowResult>() = { visibleRow->NodeID, state->_FrameCurrentRow, isCursor || isSelected,
            visibleRow->IsExpanded != 0, visibleRow->IndentLevel };
        BeginParent(&row);
        state->_FrameCurrentColumn = state->_FrameParams.ColumnCount > 0 ? 0 : -1;

        if (state->_FrameParams.ColumnCount > 0)
        {
            GridCore::EmitFrozenSpacer(state->GridState);
            return row;
        }

        if (visibleRow) EmitIndentAndChevron(state, *visibleRow, rowHeight, rowCR);

        return row;
    }

    ElementResult EndRow(State* state)
    {
        Element* row = GetCurrentParent();
        i64 visibleIndex = state->_FrameCurrentRow;
        const VisibleRow* visibleRow = VisibleRowAt(state, visibleIndex);
        state->_FrameCurrentRow++;
        state->_FrameCurrentColumn = -1;
        EndParent();
        ElementResult result = ResultFromElement(row);
        if (!visibleRow) return result;

        if (state->_FrameChevronClicked)
        {
            const bool expanded = !visibleRow->IsExpanded;
            if ((state->_FrameChevronModifiers & ::Input::Modifier::Alt) != 0)
            {
                ExpandMapSetSubtrees(&state->ExpandState, state->_FrameParams.Nodes, state->_FrameParams.NodeCount, &visibleRow->NodeID, 1,
                    expanded);
                state->ToggledNodeID = visibleRow->NodeID;
                state->ToggledExpanded = expanded;
            }
            else
            {
                Toggle(state, visibleRow->NodeID, expanded);
            }
            return result;
        }

        if (result.Activated())
        {
            if (state->_FrameParams.MultiSelect)
            {
                u16 mods = result.Modifiers;
                if (::Input::HasMultiSelectModifier(mods))
                {
                    ListCore::SelectionToggle(state->Selection, visibleRow->NodeID);
                    state->CursorNodeID = visibleRow->NodeID;
                }
                else if ((mods & ::Input::Modifier::Shift) != 0)
                {
                    i64 anchorIndex = FindVisibleIndexForNodeID(state, state->AnchorNodeID);
                    if (anchorIndex < 0)
                    {
                        anchorIndex = visibleIndex;
                        state->AnchorNodeID = visibleRow->NodeID;
                    }
                    SelectRange(state, anchorIndex, visibleIndex);
                    state->CursorNodeID = visibleRow->NodeID;
                }
                else
                {
                    SelectSingle(state, visibleIndex);
                }
            }
            else
            {
                SelectSingle(state, visibleIndex);
            }
        }

        if (result.MouseDoubleClicked(MouseButton::Left) && visibleRow->HasChildren)
        {
            Toggle(state, visibleRow->NodeID, !visibleRow->IsExpanded);
        }

        if (result.Activating() && state->_FrameParams.MultiSelect && !::Input::HasMultiSelectModifier(result.Modifiers)
            && (result.Modifiers & ::Input::Modifier::Shift) == 0)
        {
            state->DragSelecting = true;
            state->DragAnchorNodeID = visibleRow->NodeID;
            state->AnchorNodeID = visibleRow->NodeID;
        }

        return result;
    }

    static void EmitIndentAndChevronForCurrentRow(State* state)
    {
        i64 visibleIndex = state->_FrameCurrentRow;
        if (visibleIndex < 0 || visibleIndex >= state->_FrameVisibleRowCount) return;

        f32 rowHeight = ListCore::RowHeight(state->Core);
        EmitIndentAndChevron(state, state->_FrameVisibleRows[visibleIndex], rowHeight, CornerRadiusForHeight(rowHeight));
    }

    Element& BeginCell(State* state, const ElementOptions& options)
    {
        i32 col = state->_FrameCurrentColumn;
        Color rowBase = ListCore::OpaqueRowColor(state->_FrameOuter ? state->_FrameOuter->Style.BackgroundColor : Color{},
            state->_FrameParams.AlternatingRows, state->_FrameCurrentRow);
        Element& cell = GridCore::BeginCell(state->GridState, col, rowBase, options, col == 0);
        if (col == 0) EmitIndentAndChevronForCurrentRow(state);
        state->_FrameCurrentColumn = col + 1;
        return cell;
    }

    ElementResult EndCell(State* state) { return GridCore::EndCell(state->GridState, state->_FrameCurrentColumn - 1); }

    Element& BeginHeader(State* state) { return GridCore::BeginHeader(state->GridState); }

    ElementResult EndHeader(State* state)
    {
        ElementResult result = GridCore::EndHeader(state->GridState);
        if (GridCore::FixedColumns(state->GridState))
        {
            ListCore::ScrollBy(state->Core, FlexDirection::Column, result.ScrollY, true);
            ListCore::ScrollBy(state->Core, FlexDirection::Row, result.ScrollX, true);
        }
        EmitTreeBody(state);
        return result;
    }

    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options)
    {
        return GridCore::BeginHeaderCell(state->GridState, col, options);
    }

    ElementResult EndHeaderCell(State* state) { return GridCore::EndHeaderCell(state->GridState); }

    Result EndBuild(State* state)
    {
        GridCore::EndFrame(state->GridState);
        ElementResult coreResult = ListCore::EndBuild(state->Core, S("__tv_scrollbar"),
            (state->_FrameBodyWrapped && GridCore::FixedColumns(state->GridState)) ? S("__tree_hscrollbar") : nullptr);
        GridCore::SetViewportWidth(state->GridState, ListCore::ViewportExtent(state->Core, FlexDirection::Row));

        if (state->_FrameBodyWrapped)
        {
            EndParent();
        }

        if (ListCore::SelectionCount(state->Selection) > 0 || state->CursorNodeID != 0)
        {
            bool plainEmptyClick = coreResult.Activated() && !::Input::HasMultiSelectModifier(coreResult.Modifiers)
                                   && (coreResult.Modifiers & ::Input::Modifier::Shift) == 0;
            if (coreResult.Cancelled || plainEmptyClick)
            {
                SelectOnlyNode(state, 0);
            }
        }

        EndParent();
        ResultFromElement(state->_FrameOuter);

        state->_FrameOuter->DataAs<Result>() = { state->_FrameVisibleRowCount, FirstVisibleRow(state), LastVisibleRow(state),
            state->CursorNodeID, SelectionCount(state) };
        Result result = MakeResult<Result>(coreResult, state->_FrameOuter);
        if (state->ToggledNodeID != 0)
        {
            result.Toggled = true;
            result.ToggledNodeID = state->ToggledNodeID;
            result.Expanded = state->ToggledExpanded;
            state->ToggledNodeID = 0;
        }
        return result;
    }
}
