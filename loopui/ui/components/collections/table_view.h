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
    void ReleaseState(State* state); // frees the table's own reservations; optional
    u64 GetCursorRowID(const State* state);
    void SetCursorRowID(State* state, u64 rowID);
    void SelectOnlyRow(State* state, u64 rowID);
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
        i64 ItemCount = 0;                  // total number of data rows
        const u64* RowIDs = nullptr;        // complete row-ID order; required for virtualized multi-select/navigation
        const u8* RowSelectable = nullptr;  // optional per-row flags; null means every row is selectable
        f32 RowHeight = 0.0f;               // uniform row height in pixels; 0 uses DefaultRowHeight(size)
        Column* Columns = nullptr;
        u32 ColumnCount = 0;
        ColumnLayoutMode ColumnLayout = ColumnLayoutMode::Flex;
        u32 FrozenColumnCount =
            0; // pin the first N columns so they stay visible while scrolling horizontally (ColumnLayoutMode::Fixed only)
        i32 SortColumnIndex = -1; // currently sorted column (-1 = none)
        SortDirection SortDirection = SortDirection::None;
        f32 DividerSpacing = 0.0f;
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        f32 ColumnDividerThickness = 0.0f;
        Opt<Color> ColumnDividerColor = {};
        ElementOptions HeaderOptions = {}; // caller overrides for the header container
        Opt<Padding> BodyPadding = {};     // padding inside the scroll content (above first / below last row)
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false; // wheel notches move whole rows
        u8 ShowHeader : 1 = true;
        u8 CustomHeader : 1 = false; // if true, caller uses BeginHeader/Cell/End
        u8 MultiSelect : 1 = false;  // enable platform toggle/Shift range selection and Select All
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
        static constexpr const SChar* TypeName = S("tableView");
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
