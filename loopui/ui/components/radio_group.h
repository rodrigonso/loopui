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

    // Stacks its items vertically; Horizontal() lays them out in a row.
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

    // One item of a RadioGroup, __item:N. Its name is its label.
    struct RadioItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("radioItem");
        struct Data
        {
            SString Label = {};
            Color SelectedColor = {};
            ElementID Group = {};
            u16 CircleSize = 0;
            u8 Selected : 1 = false;
            u8 Cursor : 1 = false; // where the group's keyboard focus sits
            AnimColor Fill = {};
            AnimFloat Dot = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct RadioGroupResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("radioGroup");
        struct Data
        {
            SString Value = {}; // the selected item's label
            i32 Selected = -1;
            i32 Cursor = -1;
            u32 Count = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        i32 Selected = -1; // the new selection when Changed, otherwise the one passed in
        u8 Changed : 1 = false;
    };

    // Picks one of count items, or none while selected is -1. The group is a single keyboard
    // stop: the arrow keys move the selection to the next enabled item either way round, wrapping,
    // Home and End go to the first and last, and Space or Enter picks the focused item.
    RadioGroupResult RadioGroup(const SChar* id, const RadioGroupItem* items, u32 count, i32 selected, const RadioGroupOptions& options = {});
}