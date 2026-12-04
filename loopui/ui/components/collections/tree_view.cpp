#include "loopui/pch.h"
#include "loopui/ui/components/collections/tree_view.h"
#include "loopui/ui/components/collections/tree_internals.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/collections/grid_core.h"
#include "loopui/ui/components/collections/selection_core.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/scrollbar.h"

namespace UI::TreeView
{
    struct State
    {
        ListCore::State* Core = nullptr;
        SelectionCore::State Sel = {};
        TypeAhead::State TypeAhead = {};
        GridCore::State* GridState = nullptr;
        ExpandMap ExpandState;

        // The last node the user opened or closed since EndBuild last reported one.
        u64 ToggledNodeID = 0;
        u8 ToggledExpanded : 1 = false;
        // Deferred ancestor expansion for RevealNode called outside BeginBuild..EndBuild.
        u64 PendingRevealNodeID = 0;
        u8 PendingRevealBuilds = 0;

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
        SArray<VisibleRow> Rows = {};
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

    static i64 FindVisibleIndexForNodeID(const State* state, u64 nodeID)
    {
        for (i64 i = 0; i < state->_FrameVisibleRowCount; ++i)
        {
            if (state->_FrameVisibleRows[i].NodeID == nodeID) return i;
        }
        return -1;
    }

    static SelectionCore::Rows RowsOf(const State* state)
    {
        SelectionCore::Rows rows = {};
        rows.Count = state->_FrameVisibleRowCount;
        rows.IDAt = [](const void* context, i64 index) { return ((const State*)context)->_FrameVisibleRows[index].NodeID; };
        rows.IndexOf = [](const void* context, u64 id) { return FindVisibleIndexForNodeID((const State*)context, id); };
        rows.Context = state;
        return rows;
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
        ExpandMapRelease(&state->ExpandState);
        SArray_ReleaseOwned(&state->Rows);
        state->_FrameParams = {};
        state->_FrameVisibleRows = nullptr;
        state->_FrameVisibleRowCount = 0;
        state->FlattenedNodes = nullptr;
        state->FlattenedNodeCount = 0;
        state->FlattenedNodesRevision = 0;
        state->PendingRevealNodeID = 0;
        state->PendingRevealBuilds = 0;
    }

    u64 GetCursorNodeID(const State* state) { return state ? state->Sel.Cursor : 0; }

    void SetCursorNodeID(State* state, u64 nodeID)
    {
        if (state) state->Sel.Cursor = nodeID;
    }

    bool IsSelected(const State* state, u64 nodeID) { return state && SelectionCore::Contains(&state->Sel, nodeID); }

    void SelectOnlyNode(State* state, u64 nodeID)
    {
        if (state) SelectionCore::SelectOnly(&state->Sel, nodeID);
    }

    void RequestFocus(State* state)
    {
        if (state) state->_FocusRequested = true;
    }

    i64 SelectionCount(const State* state) { return state ? SelectionCore::Count(&state->Sel) : 0; }

    void ClearSelection(State* state)
    {
        if (state) SelectionCore::Clear(&state->Sel);
    }

    void SelectAll(State* state)
    {
        if (state) SelectionCore::SelectAll(&state->Sel, RowsOf(state));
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
            i64 cursor = FindVisibleIndexForNodeID(state, state->Sel.Cursor);
            if (cursor >= 0) return cursor;

            i64 nodeIndex = FindNodeIndexForID(params, state->Sel.Cursor);
            for (i64 hops = 0; nodeIndex >= 0 && hops < params.NodeCount; ++hops)
            {
                const u64 parentID = params.Nodes[nodeIndex].ParentID;
                if (parentID == 0) break;

                cursor = FindVisibleIndexForNodeID(state, parentID);
                if (cursor >= 0) return cursor;
                nodeIndex = FindNodeIndexForID(params, parentID);
            }
            return -1;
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
                moved = ListCore::Navigate(state->Core, nav, &cursor) && cursor >= 0;
            }

            if (!moved) return;
            state->Sel.Cursor = state->_FrameVisibleRows[cursor].NodeID;
            ListCore::EnsureRowVisible(state->Core, cursor);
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
                const u64 previous = state->Sel.Cursor;
                TreeViewNavigate(state, NavigateFromEvent(*event));

                if (state->Sel.Cursor != previous)
                {
                    SelectionCore::CursorMoved(&state->Sel, RowsOf(state), previous, event->Modifiers, state->_FrameParams.MultiSelect);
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
        bool ExpandAncestors(State* state, const Params& params, u64 nodeID)
        {
            if (!params.Nodes || params.NodeCount <= 0 || nodeID == 0) return false;
            const i64 index = FindNodeIndexForID(params, nodeID);
            if (index < 0) return false;
            u64 parentID = params.Nodes[index].ParentID;
            for (i64 hops = 0; parentID != 0 && hops < params.NodeCount; ++hops)
            {
                if (parentID == nodeID) break;
                ExpandMapSet(&state->ExpandState, parentID, true);
                const i64 parent = FindNodeIndexForID(params, parentID);
                if (parent < 0) break;
                const u64 nextParent = params.Nodes[parent].ParentID;
                if (nextParent == parentID) break;
                parentID = nextParent;
            }
            return true;
        }
    }

    void Navigate(State* state, const Input::NavigateInfo& nav) { TreeViewNavigate(state, nav); }

    void RevealNode(State* state, u64 nodeID, bool select)
    {
        if (!state || nodeID == 0) return;
        if (state->_FrameOuter && ExpandAncestors(state, state->_FrameParams, nodeID))
        {
            state->PendingRevealNodeID = 0;
            state->PendingRevealBuilds = 0;
        }
        else
        {
            state->PendingRevealNodeID = nodeID;
            state->PendingRevealBuilds = 4;
        }
        if (select) SelectOnlyNode(state, nodeID);
        else state->Sel.Cursor = nodeID;
        // A few builds: nodes the app gives lazily arrive once it sees the parents open.
        SelectionCore::RequestReveal(&state->Sel, nodeID);
    }

    static void RevealPending(ListCore::State* core, void* context)
    {
        State* state = (State*)context;
        SelectionCore::RevealPending(&state->Sel, RowsOf(state), core);
    }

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

        SelectionCore::UpdateDrag(&state->Sel, RowsOf(state), state->Core, scroll, params.MultiSelect);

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

        if (state->PendingRevealNodeID != 0)
        {
            if (ExpandAncestors(state, params, state->PendingRevealNodeID) || state->PendingRevealBuilds <= 1)
            {
                state->PendingRevealNodeID = 0;
                state->PendingRevealBuilds = 0;
            }
            else
            {
                --state->PendingRevealBuilds;
            }
        }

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
            if (!state->Rows.OwnedArena) state->Rows = SArray_MakeOwned<VisibleRow>(1024, "tree rows");
            state->_FrameVisibleRowCount = FlattenTree(
                &state->Rows, frameArena, params.Nodes, params.NodeCount, &state->ExpandState, &state->_FrameVisibleRows, params.ForceExpanded);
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
            GridCore::BeginFrame(state->GridState, state->Core, GridCore::ParamsOf(params, treeSize, Theme::GetColor(Theme::ColorToken::Background)), outerWidth);

            if (params.CustomHeader)
            {
                return outer;
            }
            if (params.ShowHeader)
            {
                GridCore::EmitDefaultHeader(state->GridState);
            }
        }
        else
        {
            GridCore::SkipFrame(state->GridState);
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
        const bool isCursor = visibleRow && visibleRow->NodeID == state->Sel.Cursor;
        const bool isSelected = visibleRow && SelectionCore::Contains(&state->Sel, visibleRow->NodeID);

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

        const SelectionCore::Rows rows = RowsOf(state);
        const bool multiSelect = state->_FrameParams.MultiSelect;
        if (result.Activated()) SelectionCore::Click(&state->Sel, rows, visibleIndex, result.Modifiers, multiSelect);
        if (result.MouseDoubleClicked(::Input::PointerButton::Left) && visibleRow->HasChildren) Toggle(state, visibleRow->NodeID, !visibleRow->IsExpanded);
        if (result.Activating()) SelectionCore::PressRow(&state->Sel, rows, visibleIndex, result.Modifiers, multiSelect);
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
        EmitTreeBody(state);
        return result;
    }

    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options)
    {
        return GridCore::BeginHeaderCell(state->GridState, col, options);
    }

    ElementResult EndHeaderCell(State* state) { return GridCore::EndHeaderCell(state->GridState); }

    namespace
    {
        SString VisibleLabelAt(i64 visibleRow, void* context)
        {
            const State* state = static_cast<const State*>(context);
            return state->_FrameParams.LabelAt(state->_FrameVisibleRows[visibleRow].OriginalIndex, state->_FrameParams.LabelContext);
        }

        void ApplyTypeAhead(State* state, SString typed)
        {
            if (!state->_FrameParams.LabelAt || !TypeAhead::Feed(&state->TypeAhead, typed)) return;
            const u64 previous = state->Sel.Cursor;
            const i64 found = TypeAhead::Find(state->TypeAhead, state->_FrameVisibleRowCount, FindVisibleIndexForNodeID(state, previous), VisibleLabelAt, state);
            if (found < 0) return;
            state->Sel.Cursor = state->_FrameVisibleRows[found].NodeID;
            SelectionCore::CursorMoved(&state->Sel, RowsOf(state), previous, 0, state->_FrameParams.MultiSelect);
            ListCore::EnsureRowVisible(state->Core, found);
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }
    }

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

        SelectionCore::ClearOnEmptyClick(&state->Sel, coreResult);
        ApplyTypeAhead(state, coreResult.Text);

        EndParent();
        ResultFromElement(state->_FrameOuter);

        state->_FrameOuter->DataAs<Result>() = { state->_FrameVisibleRowCount, FirstVisibleRow(state), LastVisibleRow(state),
            state->Sel.Cursor, SelectionCount(state) };
        Result result = MakeResult<Result>(coreResult, state->_FrameOuter);
        state->_FrameOuter = nullptr;
        state->_FrameParams.Nodes = nullptr;
        state->_FrameParams.NodeCount = 0;
        state->_FrameParams.Columns = nullptr;
        state->_FrameParams.ColumnCount = 0;
        state->_FrameParams.LabelAt = nullptr;
        state->_FrameParams.LabelContext = nullptr;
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
