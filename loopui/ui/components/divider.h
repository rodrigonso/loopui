#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    struct DividerOptions : OptionsBase<DividerOptions, OptionCap::Box | OptionCap::Place | OptionCap::Interaction>
    {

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
