#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    struct LinkOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(LinkOptions)
        S_UI_PLACE_BUILDERS(LinkOptions)
        S_UI_SURFACE_BUILDERS(LinkOptions)
        S_UI_TEXT_BUILDERS(LinkOptions)
        S_UI_INTERACTION_BUILDERS(LinkOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_SIZE_BUILDERS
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
