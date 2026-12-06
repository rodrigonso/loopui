#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/components/composites/collections/list_core.h"
#include "loopui/ui/components/composites/collections/selection_core.h"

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

    struct HeaderEvent
    {
        i32 SortColumn = -1;
        SortDirection SortDirection = SortDirection::None;
        u8 SortChanged : 1 = false;
        u8 HeaderRightClicked : 1 = false;
    };

    struct BodyParams
    {
        ListCore::Params ListParams = {};
        SelectionCore::Rows Rows = {};
        Opt<Padding> BodyPadding = {};
        ListCore::EventHandler HandleEvent = nullptr;
        void* EventContext = nullptr;
        const SChar* WrapperID = nullptr;
        u8 HasColumns : 1 = true;
        u8 FitHeight : 1 = false;
        u8 MultiSelect : 1 = false;
        u8 KeyboardFocusable : 1 = true;
        u8 SuppressKeyboardFocusRing : 1 = false;
    };

    void BeginBody(State* state, ListCore::State* core, SelectionCore::State* sel, const BodyParams& params, bool* focusRequested);
    ElementResult EndBody(State* state, ListCore::State* core, SelectionCore::State* sel, bool wrapped, const SChar* hScrollbarID);

    void SetViewportWidth(State* state, f32 viewportWidth);
    f32 FrozenWidth(const State* state);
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
    }

    void RenderBodyColumnOverlays(Element* element);
}
