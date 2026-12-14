#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::Link
{
    struct Options : OptionsBase<Options, OptionCap::Text | OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("link");
        struct Data
        {
            bool HoverUnderline = false;
            SString Label = {};
            bool Underlined = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Result End();

    Result Build(const SChar* id, SString label, const Options& options = {});
}
