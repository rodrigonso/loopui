#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/components/collections/grid_core.h"

namespace UI::TableView
{
    struct State;

    using Column = GridCore::Column;
    using ColumnSizeKind = GridCore::ColumnSizeKind;
    using SortDirection = GridCore::SortDirection;
    using ColumnLayoutMode = GridCore::LayoutMode;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);
    u64 GetCursorRowID(const State* state);
    void SetCursorRowID(State* state, u64 rowID);
    void SelectOnlyRow(State* state, u64 rowID);
    // Puts the cursor on the row (selecting only it, with `select`) and scrolls it into view once it
    // is built, within the next few builds.
    void RevealRow(State* state, u64 rowID, bool select = true);
    bool IsRowSelected(const State* state, u64 rowID);
    i64 SelectionCount(const State* state);
    void RequestFocus(State* state);
    void Navigate(State* state, i64 itemCount, const Input::NavigateInfo& nav);
    f32 RowHeight(const State* state);
    f32 DefaultRowHeight(ComponentSize size);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    bool SortChanged(const State* state);
    i32 SortClickedColumn(const State* state);
    SortDirection SortClickedDirection(const State* state);
    bool HeaderRightClicked(const State* state);

    struct Params
    {
        i64 ItemCount = 0;
        const u64* RowIDs = nullptr;
        const u8* RowSelectable = nullptr;
        // Non-zero: change it whenever RowIDs or RowSelectable change, and the table skips
        // comparing every row each build while it, the pointers and the count stay the same.
        u64 RowsRevision = 0;
        f32 RowHeight = 0.0f;
        Column* Columns = nullptr;
        u32 ColumnCount = 0;
        ColumnLayoutMode ColumnLayout = ColumnLayoutMode::Flex;
        u32 FrozenColumnCount =
            0;
        i32 SortColumnIndex = -1;
        SortDirection SortDirection = SortDirection::None;
        f32 DividerSpacing = 0.0f;
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        f32 ColumnDividerThickness = 0.0f;
        Opt<Color> ColumnDividerColor = {};
        ElementOptions HeaderOptions = {};
        Opt<Padding> BodyPadding = {};
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false;
        u8 ShowHeader : 1 = true;
        u8 CustomHeader : 1 = false;
        u8 MultiSelect : 1 = false;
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
        static constexpr const SChar* TypeName = LOOPUI_S("tableView");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
    };

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result EndBuild(State* state);

    Element& BeginHeader(State* state);
    ElementResult EndHeader(State* state);

    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options = {});
    ElementResult EndHeaderCell(State* state);

    Element& BeginRow(State* state, u64 rowID, const ElementOptions& options = {});
    ElementResult EndRow(State* state);

    Element& BeginCell(State* state, const ElementOptions& options = {});
    ElementResult EndCell(State* state);
}
