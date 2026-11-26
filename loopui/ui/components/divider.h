#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    struct DividerOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(DividerOptions)
        S_UI_PLACE_BUILDERS(DividerOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_INTERACTION_BUILDERS(DividerOptions)
        S_UI_NO_SURFACE_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        Opt<Color> _Color = {};

        DividerOptions& Horizontal()
        {
            Layout.Direction = FlexDirection::Row;
            return *this;
        }
        DividerOptions& Vertical()
        {
            Layout.Direction = FlexDirection::Column;
            return *this;
        }

        DividerOptions& Color(::Color c)
        {
            _Color = c;
            return *this;
        }
    };

    struct DividerResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("divider");
    };

    u16 DividerThickness();

    DividerResult Divider(const SChar* id, const DividerOptions& options = {});
}
