#pragma once
#include "loopui/ui/components/flyouts/dropdown_menu.h"
#include "loopui/core/types/sstring.h"

namespace UI::MenuBar
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Close(State* state);

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("menuBar");
        struct Data
        {
            i32 Count = 0;
            i32 OpenIndex = -1;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 OpenIndex = -1;
    };

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    Result EndBuild(State* state);

    DropdownMenu::State* BeginMenu(const SChar* id, State* state, SString label, const DropdownMenu::Options& options = {});
    DropdownMenu::Result EndMenu(State* state);
}
