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
        static constexpr const SChar* TypeName = LOOPUI_S("filterableListView");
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

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    void BeginList(State* state, const ListView::Params& params);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 BuildRowCount(const State* state);
    i64 BuildRowIndex(const State* state, i64 buildIndex);

    Element& BeginRow(State* state, const ElementOptions& options = {});
    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);

    void EndList(State* state);
    Result EndBuild(State* state);

    namespace Internal
    {
        struct FilterSession
        {
            u32 LastFrameBuilt = 0;
            u8 AppearanceApplied : 1 = false;
            u8 FocusRequested : 1 = false;
        };

        struct FilterBarParams
        {
            Opt<ComponentSize> Size = {};
            const SChar* Placeholder = nullptr;
            Icons::Icon LeadingIcon = {};
            Icons::Icon LeadingButton = {};
            BorderRadius Radius = {};
            u8 ShowCloseButton : 1 = false;
            u8 AutoFocus : 1 = false;
            u8 SuppressKeyboardFocusRing : 1 = false;
            u8 CaptureTab : 1 = false;
        };

        struct FilterBarResult
        {
            TextInput::Result Input = {};
            Input::NavigateInfo Navigate = {};
            u8 ReseedCursor : 1 = false;
        };

        FilterBarResult BuildFilterBar(const SChar* id, TextInput::State* input, FilterSession* session, const FilterBarParams& params);
    }
}
