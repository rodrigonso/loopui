#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    struct SegmentedButtonItem
    {
        SString Label = {};
        Icons::Icon Icon = {};
    };

    struct SegmentedButtonOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(SegmentedButtonOptions)
        S_UI_PLACE_BUILDERS(SegmentedButtonOptions)
        S_UI_SURFACE_BUILDERS(SegmentedButtonOptions)
        S_UI_TEXT_BUILDERS(SegmentedButtonOptions)
        S_UI_INTERACTION_BUILDERS(SegmentedButtonOptions)
        S_UI_SIZE_BUILDERS(SegmentedButtonOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        Opt<Color> _ActiveBgColor = {};
        Opt<Color> _ActiveFontColor = {};
        Opt<Color> _InactiveFontColor = {};

        SegmentedButtonOptions& ActiveBgColor(Color c)
        {
            _ActiveBgColor = c;
            return *this;
        }
        SegmentedButtonOptions& ActiveFontColor(Color c)
        {
            _ActiveFontColor = c;
            return *this;
        }
        SegmentedButtonOptions& InactiveFontColor(Color c)
        {
            _InactiveFontColor = c;
            return *this;
        }
    };

    struct SegmentedButtonResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("segmentedButton");
        struct Data
        {
            SegmentedButtonItem* Items = nullptr;
            u32 Count = 0;
            i32 ActiveIndex = -1;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        i32 ClickedIndex = -1;
    };

    SegmentedButtonResult SegmentedButton(const SChar* id, SegmentedButtonItem* items, u32 count, i32 activeIndex,
        const SegmentedButtonOptions& options = {});
}
