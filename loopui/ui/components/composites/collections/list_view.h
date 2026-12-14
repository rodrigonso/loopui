#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/composites/collections/collections.h"

namespace UI::ListView
{
    struct State;

    using LabelFn = Collections::LabelFn;
    using ReorderMove = Collections::ReorderMove;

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

    State* MakeState();
    void ReleaseState(State* state);

    i64 CursorIndex(const State* state);
    void SetCursorKey(State* state, u64 key);
    // Puts the cursor on the row with this key and scrolls it into view on the next build.
    void RevealKey(State* state, u64 key);
    bool SelectFirstRow(State* state, const Model& model);

    f32 DefaultRowHeight(Opt<ComponentSize> size = {});
    f32 MeasureContentHeight(const Model& rows, f32 dividerThickness);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 VisibleRowCount(const State* state);
    i64 VisibleRowIndex(const State* state, i64 buildIndex);
    f32 ScrollPixels(const State* state);

    struct Params
    {
        Model Rows = {};
        u64 RowsRevision = 0;
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        Input::NavigateInfo InitialNavigation = {};
        LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
        u8 RevealCursor : 1 = false;
        u8 Submit : 1 = false;
        u8 AlternatingRows : 1 = false;
        u8 RowSnap : 1 = false;
        u8 AllowReorder : 1 = false;
        u8 AnchorScroll : 1 = false;
        KeyboardOps FilterKeyboard = {};
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("listView");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena);
        i64 ActivatedIndex = -1;
        ReorderMove Reorder = {};
        u8 ReorderActive : 1 = false;
        u8 Cancelled : 1 = false;
    };

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result End(State* state);

    Element& BeginRow(State* state, const ElementOptions& options = {});
    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);
}
