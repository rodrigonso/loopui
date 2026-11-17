#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    // .Underline() keeps the underline on at rest; otherwise it appears while the pointer is over
    // the link. .FontColor(), .FontSize() and .FontFamily() style the label.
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
        static constexpr const SChar* TypeName = S("link");
        struct Data
        {
            SString Label = {};
            bool Underlined = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // An inline text hyperlink: accent text that activates on click, Enter or Space. It reports
    // Activated() and leaves navigation to the caller.
    LinkResult Link(const SChar* id, SString label, const LinkOptions& options = {});
}
