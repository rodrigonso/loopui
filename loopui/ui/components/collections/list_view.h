#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/reorder_core.h"
#include "loopui/ui/components/collections/collection_data.h"

namespace UI::ListView
{
    struct State;

    inline constexpr u64 InvalidRowKey = 0;

    // Keys must remain stable across model changes. Non-selectable rows participate in layout
    // but not cursor navigation or activation.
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
    };

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    i64 GetCursorIndex(const State* state);
    void SetCursorKey(State* state, u64 key);
    void SelectFirstRow(State* state, const Model& model);

    f32 DefaultRowHeight(ComponentSize size);
    f32 MeasureContentHeight(const Model& rows, f32 dividerThickness);

    // Valid between BeginBuild and EndBuild.
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    // Reorder-enabled callers build this projected sequence with indexed BeginRow.
    i64 BuildRowCount(const State* state);
    i64 BuildRowIndex(const State* state, i64 buildIndex);

    struct Params
    {
        Model Rows = {};
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        Input::NavigateInfo InitialNavigation = {};
        u8 RevealCursor : 1 = false;
        u8 Submit : 1 = false;
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false; // wheel notches move whole rows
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
        static constexpr const SChar* TypeName = S("listView");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
        i64 ActivatedIndex = -1;
        ReorderCore::Move Reorder = {};
        // Includes press/release/cancel frames; gate competing dispatch.
        u8 ReorderActive : 1 = false;
    };

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result EndBuild(State* state);

    // The returned row's ComponentData is available for caller-owned state.
    Element& BeginRow(State* state, const ElementOptions& options = {});
    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);
}
