#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    struct LinkOptions : OptionsBase<LinkOptions, OptionCap::Text | OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
    };

    struct LinkResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("link");
        struct Data
        {
            SString Label = {};
            bool Underlined = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    LinkResult Link(const SChar* id, SString label, const LinkOptions& options = {});
}
