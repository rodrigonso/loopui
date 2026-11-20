#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/flyouts/flyout_core.h"

// An anchored floating panel holding whatever the caller builds into it: a few settings, a
// filter form, a detail card. DropdownMenu is the one for a list of commands.
namespace UI::Popover
{
    // Width, MinWidth, MaxWidth and MaxHeight in pixels size the panel; the rest styles it.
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

        // The side of the anchor it opens on. It flips when that side has no room; Auto takes
        // whichever side has more.
        Options& Side(FlyoutCore::Anchor side)
        {
            _Side = side;
            return *this;
        }
        // The space between anchor and panel.
        Options& AnchorGap(u16 gap)
        {
            _AnchorGap = gap;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("popover");
        struct Data
        {
            bool Open = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 IsOpen : 1 = false;
        u8 Closed : 1 = false; // the close animation finished this frame
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the popover's own reservations; optional

    // True from Open until the close animation finishes.
    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);
    void Toggle(State* state);

    // Returns whether to build content: true while the panel is open. EndBuild is called either way.
    bool BeginBuild(const SChar* id, State* state, const ElementResult& anchor, const Options& options = {});
    bool BeginBuild(const SChar* id, State* state, Rect32 anchorRect, const Options& options = {});
    Result EndBuild(State* state);
}