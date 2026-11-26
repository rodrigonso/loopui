#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/collections/grid_core.h"
#include "loopui/ui/components/type_ahead.h"

namespace UI::TreeView
{
    struct State;
    using Column = GridCore::Column;
    using ColumnSizeKind = GridCore::ColumnSizeKind;
    using ColumnLayoutMode = GridCore::LayoutMode;
    using SortDirection = GridCore::SortDirection;

    struct Node
    {
        u64 ID = 0;
        u64 ParentID = 0;
        u8 HasChildren : 1 = false;
    };

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    u64 GetCursorNodeID(const State* state);
    void SetCursorNodeID(State* state, u64 nodeID);

    bool IsSelected(const State* state, u64 nodeID);
    void SelectOnlyNode(State* state, u64 nodeID);
    i64 SelectionCount(const State* state);
    void ClearSelection(State* state);
    void SelectAll(State* state);

    void RequestFocus(State* state);
    void Navigate(State* state, const Input::NavigateInfo& nav);
    // Opens the node's ancestors, puts the cursor on it (selecting only it, with `select`), and scrolls
    // its row into view once it is built, within the next few builds. Ancestors come from the nodes
    // the build is given.
    void RevealNode(State* state, u64 nodeID, bool select = true);

    bool IsExpanded(const State* state, u64 nodeID);
    void SetExpanded(State* state, u64 nodeID, bool expanded);
    void SetSubtreesExpanded(State* state, const Node* nodes, i64 nodeCount, const u64* rootIDs, i64 rootCount, bool expanded);
    void ExpandAll(State* state);
    void CollapseAll(State* state);
    // Changes whenever any node opens or closes, by the user or the app: rebuild nodes given lazily when it does.
    u32 ExpansionRevision(const State* state);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);

    f32 RowHeight(const State* state);
    f32 DefaultRowHeight(ComponentSize size);

    u8 RowIndentLevel(const State* state, i64 visibleRow);
    bool RowIsExpanded(const State* state, i64 visibleRow);
    bool RowHasChildren(const State* state, i64 visibleRow);
    u64 RowNodeID(const State* state, i64 visibleRow);
    i64 RowNodeIndex(const State* state, i64 visibleRow);

    struct Params
    {
        Node* Nodes = nullptr;
        i64 NodeCount = 0;
        // Non-zero: change it whenever the nodes change, and the view reuses its rows while it, the
        // nodes and the expansion stay the same, instead of walking every node each build.
        u64 NodesRevision = 0;
        f32 RowHeight = 0.0f;
        f32 IndentWidth = 0.0f;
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
        TypeAhead::LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
        u8 MultiSelect : 1 = false;
        u8 ShowExpandIcons : 1 = true;
        u8 ShowHeader : 1 = true;
        u8 CustomHeader : 1 = false;
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false;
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
        static constexpr const SChar* TypeName = LOOPUI_S("treeView");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }

        // The user opened or closed ToggledNodeID (the last one, when several changed) since the
        // previous EndBuild; Alt+click toggles its subtree too. ExpansionRevision counts every change.
        u64 ToggledNodeID = 0;
        u8 Toggled : 1 = false;
        u8 Expanded : 1 = false;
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
