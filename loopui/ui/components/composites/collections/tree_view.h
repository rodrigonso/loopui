#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/composites/collections/collections.h"

namespace UI::TreeView
{
    struct State;
    using Column = Collections::Column;
    using ColumnSizeKind = Collections::ColumnSizeKind;
    using ColumnLayoutMode = Collections::ColumnLayoutMode;
    using SortDirection = Collections::SortDirection;
    using LabelFn = Collections::LabelFn;

    struct Node
    {
        u64 ID = 0;
        u64 ParentID = 0;
        u8 HasChildren : 1 = false;
    };

    State* MakeState();
    void ReleaseState(State* state);

    u64 CursorNodeID(const State* state);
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

    struct RowInfo
    {
        u64 NodeID = 0;
        i64 NodeIndex = -1;
        u8 IndentLevel = 0;
        u8 IsExpanded : 1 = false;
        u8 HasChildren : 1 = false;
    };

    f32 RowHeight(const State* state);
    f32 DefaultRowHeight(Opt<ComponentSize> size = {});
    RowInfo Row(const State* state, i64 visibleRow);

    struct Params
    {
        // Nodes may appear in any order; parent-child links come from ParentID and siblings keep array order.
        const Node* Nodes = nullptr;
        i64 NodeCount = 0;
        // Non-zero: change it whenever the nodes change, and the view reuses its rows while it, the
        // nodes and the expansion stay the same, instead of walking every node each build.
        u64 NodesRevision = 0;
        f32 RowHeight = 0.0f;
        f32 IndentWidth = 0.0f;
        Column* Columns = nullptr;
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
        LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
        u8 MultiSelect : 1 = false;
        u8 ShowExpandIcons : 1 = true;
        u8 ShowHeader : 1 = true;
        u8 CustomHeader : 1 = false;
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false;
        u8 ForceExpanded : 1 = false;
        u8 AllowColumnReorder : 1 = false;
        u8 RevealCursor : 1 = false;
        u8 Submit : 1 = false;
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("treeView");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena);

        // A clicked row or the visible cursor row on submission.
        RowInfo ActivatedRow = {};

        // The user opened or closed ToggledNodeID (the last one, when several changed) since the
        // previous End; Alt+click toggles its subtree too. ExpansionRevision counts every change.
        u64 ToggledNodeID = 0;
        i32 SortColumn = -1;
        SortDirection SortDirection = SortDirection::None;
        i32 ReorderFromColumn = -1;
        i32 ReorderToColumn = -1;
        u8 Toggled : 1 = false;
        u8 Expanded : 1 = false;
        u8 SortChanged : 1 = false;
        u8 HeaderRightClicked : 1 = false;
        u8 ColumnsReordered : 1 = false;
    };

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result End(State* state);

    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);

    Element& BeginHeader(State* state);
    ElementResult EndHeader(State* state);
    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options = {});
    ElementResult EndHeaderCell(State* state);
    Element& BeginCell(State* state, u32 col, const ElementOptions& options = {});
    ElementResult EndCell(State* state);
}
