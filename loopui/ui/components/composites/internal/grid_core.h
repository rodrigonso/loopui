#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/components/internal/id_table.h"
#include "loopui/ui/components/composites/collections/collections.h"
#include "loopui/ui/components/composites/internal/list_core.h"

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
        IdTable Table = { .Name = "list selection" };
        u32 Revision = 0;
        u64 Cursor = 0;
        u64 Anchor = 0;
        u64 DragAnchor = 0;
        u64 Reveal = 0;
        u8 RevealBuilds = 0;
        u8 DragSelecting : 1 = false;
    };

    void Release(State* state);

    bool Contains(const State* state, u64 id);
    i64 Count(const State* state);
    u32 Revision(const State* state);

    void Clear(State* state);
    void SelectOnly(State* state, u64 id);
    void SelectAll(State* state, const Rows& rows);
    void Retain(State* state, const u64* ids, const u8* keep, i64 count, SArena* scratch);

    void Click(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect);
    void PressRow(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect);
    void HandleRowResult(State* state, const Rows& rows, i64 index, const ElementResult& result, bool multiSelect);
    void CursorMoved(State* state, const Rows& rows, u64 previousCursor, u16 modifiers, bool multiSelect);
    void UpdateDrag(State* state, const Rows& rows, ListCore::State* core, const Element& scroll, bool multiSelect);
    void ClearOnEmptyClick(State* state, const ElementResult& bodyResult);

    void RequestReveal(State* state, u64 id);
    void RevealPending(State* state, const Rows& rows, ListCore::State* core);
}

namespace UI::GridCore
{
    using ColumnSizeKind = Collections::ColumnSizeKind;
    using LayoutMode = Collections::ColumnLayoutMode;
    using SortDirection = Collections::SortDirection;
    using Column = Collections::Column;

    struct Params
    {
        Column* Columns = nullptr;
        u32 ColumnCount = 0;
        LayoutMode ColumnLayout = LayoutMode::Flex;
        u32 FrozenColumnCount = 0;
        i32 SortColumnIndex = -1;
        SortDirection SortDirection = SortDirection::None;
        f32 ColumnDividerThickness = 0.0f;
        Opt<Color> ColumnDividerColor = {};
        ElementOptions HeaderOptions = {};
        Opt<ComponentSize> ComponentSize = {};
        Color OpaqueBaseColor = {};
        u8 AllowColumnReorder : 1 = false;
    };

    template <typename ViewParams>
    Params ParamsOf(const ViewParams& view, Opt<ComponentSize> componentSize, Color opaqueBase)
    {
        Params params = {};
        params.Columns = view.Columns;
        params.ColumnCount = view.ColumnCount;
        params.ColumnLayout = view.ColumnLayout;
        params.FrozenColumnCount = view.FrozenColumnCount;
        params.SortColumnIndex = view.SortColumnIndex;
        params.SortDirection = view.SortDirection;
        params.ColumnDividerThickness = view.ColumnDividerThickness;
        params.ColumnDividerColor = view.ColumnDividerColor;
        params.HeaderOptions = view.HeaderOptions;
        params.ComponentSize = componentSize;
        params.OpaqueBaseColor = opaqueBase;
        params.AllowColumnReorder = view.AllowColumnReorder;
        return params;
    }

    template <typename ViewParams>
    ListCore::Params ListParamsOf(const ViewParams& view, i64 itemCount)
    {
        return {
            .ItemCount = itemCount,
            .RowHeight = view.RowHeight,
            .DividerSpacing = view.DividerSpacing,
            .DividerThickness = view.DividerThickness,
            .DividerColor = view.DividerColor,
            .AlternatingRows = view.AlternatingRows,
            .RowSnap = view.RowSnap,
        };
    }

    struct State;

    struct OverlayResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("gridOverlay");
        struct Data { State* Grid = nullptr; };
        static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
    };

    struct CellResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("gridCell");
        struct Data
        {
            i32 ColumnIndex = -1;
            u32 ColumnKey = 0;
            bool Header = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena)
        {
            Json::Value value = Json::MakeObject(arena, 3);
            Json::ObjectSet(arena, &value, LOOPUI_S("columnIndex"), Json::MakeNumber(data.ColumnIndex));
            Json::ObjectSet(arena, &value, LOOPUI_S("columnKey"), Json::MakeNumber(data.ColumnKey));
            Json::ObjectSet(arena, &value, LOOPUI_S("header"), Json::MakeBool(data.Header));
            return value;
        }
    };

    State* MakeState();
    void ReleaseState(State* state);

    void BeginFrame(State* state, ListCore::State* list, const Params& params, f32 outerWidth);
    // In place of BeginFrame for a frame without columns: drops what an earlier frame left, which
    // points into that frame's memory.
    void SkipFrame(State* state);
    void EndFrame(State* state);

    Element& BeginHeader(State* state);
    ElementResult EndHeader(State* state);
    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options = {});
    ElementResult EndHeaderCell(State* state);
    void EmitDefaultHeader(State* state);

    struct RowParams
    {
        u64 Key = 0;
        i64 Index = 0;
        Color OuterBackground = {};
        u32 Depth = 0;
        u8 Selected : 1 = false;
        u8 Selectable : 1 = true;
        u8 Expanded : 1 = false;
        u8 AlternatingRows : 1 = false;
        u8 HasColumns : 1 = true;
    };

    Element& BeginRow(State* state, ListCore::State* list, const RowParams& params, const ElementOptions& options = {});
    ElementResult EndRow();

    Element& BeginCell(State* state, i32 col, const ElementOptions& options = {}, bool horizontalContent = false);
    ElementResult EndCell(State* state, i32 col);

    struct HeaderEvent
    {
        i32 SortColumn = -1;
        SortDirection SortDirection = SortDirection::None;
        i32 ReorderFromColumn = -1;
        i32 ReorderToColumn = -1;
        u8 SortChanged : 1 = false;
        u8 HeaderRightClicked : 1 = false;
        u8 ColumnsReordered : 1 = false;
    };

    struct BodyParams
    {
        ListCore::Params ListParams = {};
        SelectionCore::Rows Rows = {};
        Opt<Padding> BodyPadding = {};
        ListCore::KeyboardHandler HandleKeyboard = nullptr;
        void* KeyboardContext = nullptr;
        const SChar* WrapperID = nullptr;
        u8 HasColumns : 1 = true;
        u8 FitHeight : 1 = false;
        u8 MultiSelect : 1 = false;
        u8 KeyboardFocusable : 1 = true;
        u8 SuppressKeyboardFocusRing : 1 = false;
    };

    void BeginBody(State* state, ListCore::State* core, SelectionCore::State* sel, const BodyParams& params, bool* focusRequested);
    ElementResult EndBody(State* state, ListCore::State* core, SelectionCore::State* sel, bool wrapped, const SChar* hScrollbarID);

    bool FixedColumns(const State* state);
    u32 FrozenCount(const State* state);
    u16 RowWidthPixels(const State* state);
    HeaderEvent CaptureHeaderEvent(const State* state);

    template <typename ResultT>
    inline void ApplyHeaderEvent(const State* state, ResultT* result)
    {
        const HeaderEvent header = CaptureHeaderEvent(state);
        result->SortColumn = header.SortColumn;
        result->SortDirection = header.SortDirection;
        result->SortChanged = header.SortChanged;
        result->HeaderRightClicked = header.HeaderRightClicked;
        result->ReorderFromColumn = header.ReorderFromColumn;
        result->ReorderToColumn = header.ReorderToColumn;
        result->ColumnsReordered = header.ColumnsReordered;
    }
}
