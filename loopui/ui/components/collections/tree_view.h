#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/collections/grid_core.h"

namespace UI::TreeView
{
    struct State;
    using Column = GridCore::Column;
    using ColumnSizeKind = GridCore::ColumnSizeKind;
    using ColumnLayoutMode = GridCore::LayoutMode;
    using SortDirection = GridCore::SortDirection;

    struct Node
    {
        u64 ID = 0;                 // unique identifier (used as expand-state key)
        u64 ParentID = 0;           // ID of parent node (0 = root-level)
        u8 HasChildren : 1 = false; // whether this node can expand
    };

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the tree's own reservations; optional

    // Node identity survives sorting, filtering, and collapsing.
    u64 GetCursorNodeID(const State* state);
    void SetCursorNodeID(State* state, u64 nodeID);

    bool IsSelected(const State* state, u64 nodeID);
    void SelectOnlyNode(State* state, u64 nodeID);
    i64 SelectionCount(const State* state);
    void ClearSelection(State* state);
    void SelectAll(State* state);

    void RequestFocus(State* state);
    void Navigate(State* state, const Input::NavigateInfo& nav);

    // Expand/collapse
    bool IsExpanded(const State* state, u64 nodeID);
    void SetExpanded(State* state, u64 nodeID, bool expanded);
    void SetSubtreesExpanded(State* state, const Node* nodes, i64 nodeCount, const u64* rootIDs, i64 rootCount, bool expanded);
    void ExpandAll(State* state);
    void CollapseAll(State* state);

    // Visible range valid between BeginBuild and EndBuild.
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);

    // Row metrics
    f32 RowHeight(const State* state);
    f32 DefaultRowHeight(ComponentSize size);

    u8 RowIndentLevel(const State* state, i64 visibleRow);
    bool RowIsExpanded(const State* state, i64 visibleRow);
    bool RowHasChildren(const State* state, i64 visibleRow);
    u64 RowNodeID(const State* state, i64 visibleRow);
    // Index in Params::Nodes.
    i64 RowNodeIndex(const State* state, i64 visibleRow);

    struct Params
    {
        Node* Nodes = nullptr; // full tree in pre-order
        i64 NodeCount = 0;
        f32 RowHeight = 0.0f; // 0 uses DefaultRowHeight(size)
        f32 IndentWidth = 0.0f; // 0 uses the theme default
        GridCore::Column* Columns = nullptr;
        u32 ColumnCount = 0;
        ColumnLayoutMode ColumnLayout = ColumnLayoutMode::Flex;
        u32 FrozenColumnCount = 0;
        f32 ColumnDividerThickness = 0.0f;
        Opt<Color> ColumnDividerColor = {};
        f32 DividerSpacing = 0.0f;
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        i32 SortColumnIndex = -1;
        SortDirection SortDirection = SortDirection::None;
        ElementOptions HeaderOptions = {};
        Opt<Padding> BodyPadding = {};
        u8 MultiSelect : 1 = false;
        u8 ShowExpandIcons : 1 = true;
        u8 ShowHeader : 1 = true;
        u8 CustomHeader : 1 = false;
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false; // wheel notches move whole rows
        // Shows filtered descendants without changing stored expansion state.
        u8 ForceExpanded : 1 = false;
    };

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("treeView");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
    };

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result EndBuild(State* state);

    Element& BeginRow(State* state, const ElementOptions& options = {});
    ElementResult EndRow(State* state);

    Element& BeginHeader(State* state);
    ElementResult EndHeader(State* state);
    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options = {});
    ElementResult EndHeaderCell(State* state);
    Element& BeginCell(State* state, const ElementOptions& options = {});
    ElementResult EndCell(State* state);
    bool SortChanged(const State* state);
    i32 SortClickedColumn(const State* state);
    SortDirection SortClickedDirection(const State* state);
    bool HeaderRightClicked(const State* state);
}
