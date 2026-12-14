#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::FilterableListView
{
    struct State;

    State* MakeState(u32 inputCapacity = 256);
    void ReleaseState(State* state);

    SString FilterText(State* state);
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
        ListView::ReorderMove Reorder = {};
        u8 ReorderActive : 1 = false;
        u16 SubmitModifiers = 0;
        u8 FilterChanged : 1 = false;
        u8 CloseClicked : 1 = false;
        u8 Submitted : 1 = false;
        u8 Cancelled : 1 = false;
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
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

    ListView::State* List(State* state);

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Element& BeginList(State* state, const ListView::Params& params);
    ListView::Result EndList(State* state);
    Result End(State* state);
}
