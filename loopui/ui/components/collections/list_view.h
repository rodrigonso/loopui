#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/reorder_core.h"
#include "loopui/ui/components/collections/collection_data.h"
#include "loopui/ui/components/type_ahead.h"

namespace UI::ListView
{
    struct State;

    inline constexpr u64 InvalidRowKey = 0;

    struct RowInfo
    {
        u64 Key = InvalidRowKey;
        f32 Height = 0.0f;
        f32 SpacingBefore = 0.0f;
        u8 Selectable : 1 = true;
        u8 DividerBefore : 1 = false;
        u8 Reorderable : 1 = true;
        u8 ReorderDropTarget : 1 = true;
    };

    struct Model
    {
        const RowInfo* Rows = nullptr;
        i64 Count = 0;
        f32 UniformRowHeight = 0.0f;
    };

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    i64 GetCursorIndex(const State* state);
    void SetCursorKey(State* state, u64 key);
    // Puts the cursor on the row with this key and scrolls it into view on the next build.
    void RevealKey(State* state, u64 key);
    void SelectFirstRow(State* state, const Model& model);

    f32 DefaultRowHeight(ComponentSize size);
    f32 MeasureContentHeight(const Model& rows, f32 dividerThickness);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 BuildRowCount(const State* state);
    i64 BuildRowIndex(const State* state, i64 buildIndex);

    struct Params
    {
        Model Rows = {};
        u64 RowsRevision = 0;
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        Input::NavigateInfo InitialNavigation = {};
        TypeAhead::LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
        u8 RevealCursor : 1 = false;
        u8 Submit : 1 = false;
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false;
        u8 AllowReorder : 1 = false;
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
        static constexpr const SChar* TypeName = LOOPUI_S("listView");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
        i64 ActivatedIndex = -1;
        ReorderCore::Move Reorder = {};
        u8 ReorderActive : 1 = false;
    };

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result EndBuild(State* state);

    Element& BeginRow(State* state, const ElementOptions& options = {});
    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);
}
