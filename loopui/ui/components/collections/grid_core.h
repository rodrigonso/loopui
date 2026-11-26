#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/components/collections/list_core.h"

namespace UI::GridCore
{
    enum class ColumnSizeKind : u8
    {
        Flex = 0,
        Pixels,
        Fit
    };
    enum class LayoutMode : u8
    {
        Flex = 0,
        Fixed
    };
    enum class SortDirection : u8
    {
        None = 0,
        Ascending,
        Descending
    };

    struct Column
    {
        const SChar* Header = nullptr;
        f32 FlexWeight = 1.0f;
        u16 PixelWidth = 0;
        u16 GridWidth = 0;
        u16 MinWidth = 0;
        u32 ColumnKey = 0;
        ColumnSizeKind SizeKind = ColumnSizeKind::Flex;
        Renderer::TextAlign Alignment = Renderer::TextAlign::MiddleLeft;
        u8 Resizable : 1 = true;
        u8 Sortable : 1 = false;
        ElementOptions HeaderCellOptions = {};
    };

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
        return params;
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

    State* MakeState(SArena* arena);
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

    Element& BeginCell(State* state, i32 col, Color opaqueBase, const ElementOptions& options = {}, bool horizontalContent = false);
    ElementResult EndCell(State* state, i32 col);
    void EmitFrozenSpacer(State* state);

    void SetViewportWidth(State* state, f32 viewportWidth);
    f32 FrozenWidth(const State* state);
    bool FixedColumns(const State* state);
    u32 FrozenCount(const State* state);
    u16 RowWidthPixels(const State* state);

    bool SortChanged(const State* state);
    i32 SortClickedColumn(const State* state);
    SortDirection SortClickedDirection(const State* state);
    bool HeaderRightClicked(const State* state);

    void RenderBodyColumnOverlays(Element* element);
}
