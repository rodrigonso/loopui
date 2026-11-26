#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    struct ChipOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(ChipOptions)
        S_UI_PLACE_BUILDERS(ChipOptions)
        S_UI_SURFACE_BUILDERS(ChipOptions)
        S_UI_TEXT_BUILDERS(ChipOptions)
        S_UI_INTERACTION_BUILDERS(ChipOptions)
        S_UI_SIZE_BUILDERS(ChipOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        Icons::Icon _Icon = {};
        u8 _Removable : 1 = false;
        u8 _Selectable : 1 = false;

        ChipOptions& Icon(Icons::Icon i)
        {
            _Icon = i;
            return *this;
        }
        ChipOptions& Removable(bool v = true)
        {
            _Removable = v;
            return *this;
        }
        ChipOptions& Selectable(bool selected)
        {
            _Selectable = true;
            Behavior.Selected = selected;
            return *this;
        }
    };

    struct ChipResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("chip");
        struct Data
        {
            SString Label = {};
            Icons::Icon Icon = {};
            bool Selectable = false;
            bool Selected = false;
            bool Removable = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Removed : 1 = false;
        u8 Toggled : 1 = false;
        u8 Selected : 1 = false;
    };

    ChipResult Chip(const SChar* id, SString label, const ChipOptions& options = {});

    u16 ChipHeight(ComponentSize size);
}
