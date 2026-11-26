#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI
{
    struct RadioGroupItem
    {
        SString Label = {};
        bool Disabled = false;
    };

    struct RadioGroupOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(RadioGroupOptions)
        S_UI_PLACE_BUILDERS(RadioGroupOptions)
        S_UI_SURFACE_BUILDERS(RadioGroupOptions)
        S_UI_DIRECTION_BUILDERS(RadioGroupOptions)
        S_UI_ARRANGE_BUILDERS(RadioGroupOptions)
        S_UI_TEXT_BUILDERS(RadioGroupOptions)
        S_UI_INTERACTION_BUILDERS(RadioGroupOptions)
        S_UI_SIZE_BUILDERS(RadioGroupOptions)
        Opt<Color> _SelectedColor = {};

        RadioGroupOptions& SelectedColor(Color c)
        {
            _SelectedColor = c;
            return *this;
        }
    };

    struct RadioItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("radioItem");
        struct Data
        {
            SString Label = {};
            Color SelectedColor = {};
            ElementID Group = {};
            u16 CircleSize = 0;
            u8 Selected : 1 = false;
            u8 Cursor : 1 = false;
            AnimColor Fill = {};
            AnimFloat Dot = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct RadioGroupResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("radioGroup");
        struct Data
        {
            SString Value = {};
            i32 Selected = -1;
            i32 Cursor = -1;
            u32 Count = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        i32 Selected = -1;
        u8 Changed : 1 = false;
    };

    RadioGroupResult RadioGroup(const SChar* id, const RadioGroupItem* items, u32 count, i32 selected, const RadioGroupOptions& options = {});
}