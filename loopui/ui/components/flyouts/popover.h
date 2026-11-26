#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/flyouts/flyout_core.h"

namespace UI::Popover
{
    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_DIRECTION_BUILDERS(Options)
        S_UI_ARRANGE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)

        FlyoutCore::Anchor _Side = FlyoutCore::Anchor::Bottom;
        Opt<u16> _AnchorGap = {};

        Options& Side(FlyoutCore::Anchor side)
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

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);
    void Toggle(State* state);

    bool BeginBuild(const SChar* id, State* state, const ElementResult& anchor, const Options& options = {});
    bool BeginBuild(const SChar* id, State* state, Rect32 anchorRect, const Options& options = {});
    Result EndBuild(State* state);
}