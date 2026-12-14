#pragma once
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/core/types/sstring.h"

namespace UI::MenuBar
{
    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Close(State* state);

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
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

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Result End(State* state);

    DropdownMenu::State* Menu(State* state);
    Element& BeginMenu(const SChar* id, State* state, SString label, const DropdownMenu::Options& options = {});
    DropdownMenu::Result EndMenu(State* state);
}
