#pragma once
#include "loopui/ui/ui.h"

namespace UI::ChatView
{
    using KeyFn = u64 (*)(i64 rowIndex, void* context);

    struct Params
    {
        i64 Count = 0;
        KeyFn KeyAt = nullptr;
        void* KeyContext = nullptr;
    };

    struct Options : OptionsBase<Options, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        Opt<u16> _RowGap = {};
        Opt<u16> _EstimatedRowHeight = {};

        Options& RowGap(u16 gap)
        {
            _RowGap = gap;
            return *this;
        }
        Options& EstimatedRowHeight(u16 height)
        {
            _EstimatedRowHeight = height;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("chatView");
        struct Data
        {
            i64 Count = 0;
            i64 FirstVisibleRow = 0;
            i64 LastVisibleRow = 0;
            bool AtEnd = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        bool AtEnd = false;
        bool NearStart = false;
    };

    struct State;
    State* MakeState();
    void ReleaseState(State* state);

    void ScrollToEnd(State* state);

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    bool NextRow(State* state, i64* rowIndex);
    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);
    Result End(State* state);
}
