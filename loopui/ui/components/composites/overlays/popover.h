#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI::Popover
{
    struct Options : OptionsBase<Options, OptionCap::Flow | OptionCap::Box | OptionCap::Surface | OptionCap::Interaction | OptionCap::Size>
    {
        Overlay::Anchor _Side = Overlay::Anchor::Bottom;
        Opt<u16> _AnchorGap = {};

        Options& Side(Overlay::Anchor side)
        {
            _Side = side;
            return *this;
        }
        Options& AnchorGap(u16 gap)
        {
            _AnchorGap = gap;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("popover");
        struct Data
        {
            bool Open = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 IsOpen : 1 = false;
        u8 Closed : 1 = false;
    };

    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    void Open(State* state);
    void Close(State* state);
    void Toggle(State* state);
    void Reset(State* state);
    bool IsOpen(const State* state);

    Element& Begin(const SChar* id, State* state, const ElementResult& anchor, const Options& options = {});
    Element& Begin(const SChar* id, State* state, Physical::Rect anchorRect, const Options& options = {});
    bool AcceptsContent(const State* state);
    Result End(State* state);
}
