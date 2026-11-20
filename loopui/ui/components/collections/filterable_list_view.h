#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/ui/components/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::FilterableListView
{
    struct State;

    State* MakeState(SArena* arena, u32 inputCapacity = 256);
    void ReleaseState(State* state);

    SString GetFilterText(State* state);
    void ClearFilter(State* state);
    void RequestFocus(State* state);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("filterableListView");
        struct Data
        {
            SString Filter = {};
            i64 Count = 0;
            i64 CursorIndex = -1;
            i64 FirstVisibleRow = 0;
            i64 LastVisibleRow = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i64 ActivatedIndex = -1;
        ReorderCore::Move Reorder = {};
        u8 ReorderActive : 1 = false;
        u8 FilterChanged : 1 = false;
        u8 CloseClicked : 1 = false;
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

        const SChar* _Placeholder = nullptr;
        Icons::Icon _LeadingIcon = {};
        Opt<UI::Padding> _ListPadding = {};
        u8 _AutoFocus : 1 = false;
        u8 _ShowCloseButton : 1 = false;

        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& LeadingIcon(Icons::Icon i)
        {
            _LeadingIcon = i;
            return *this;
        }
        Options& ListPadding(UI::Padding p)
        {
            _ListPadding = p;
            return *this;
        }
        Options& AutoFocus(bool v = true)
        {
            _AutoFocus = v;
            return *this;
        }
        Options& ShowCloseButton(bool v = true)
        {
            _ShowCloseButton = v;
            return *this;
        }
    };

    f32 ComputeHeight(const Options& options, const ListView::Model& rows, f32 dividerThickness);

    // BeginBuild processes the filter field before BeginList accepts the resulting row model.
    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    void BeginList(State* state, const ListView::Params& params);

    // Valid between BeginList and EndList.
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 BuildRowCount(const State* state);
    i64 BuildRowIndex(const State* state, i64 buildIndex);

    Element& BeginRow(State* state, const ElementOptions& options = {});
    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);

    void EndList(State* state);
    Result EndBuild(State* state);
}
