#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI
{
    enum class TooltipPlacement : u8
    {
        Bottom = 0,
        Top,
        Right,
        Left
    };

    inline constexpr u32 c_tooltipDelayMs = 500;

    struct TooltipOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(TooltipOptions)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(TooltipOptions)
        S_UI_TEXT_BUILDERS(TooltipOptions)
        S_UI_INTERACTION_BUILDERS(TooltipOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        TooltipPlacement _Placement = TooltipPlacement::Bottom;
        Opt<u32> _DelayMs = {};

        TooltipOptions& Placement(TooltipPlacement p)
        {
            _Placement = p;
            return *this;
        }
        TooltipOptions& Top() { return Placement(TooltipPlacement::Top); }
        TooltipOptions& Bottom() { return Placement(TooltipPlacement::Bottom); }
        TooltipOptions& Left() { return Placement(TooltipPlacement::Left); }
        TooltipOptions& Right() { return Placement(TooltipPlacement::Right); }
        TooltipOptions& Delay(u32 ms)
        {
            _DelayMs = ms;
            return *this;
        }
    };

    struct TooltipResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("tooltip");
        struct Data
        {
            SString Text = {};
            TooltipPlacement Placement = TooltipPlacement::Bottom;
            bool Open = false;

            u64 EngagedAtUs = 0;
            ElementID BubbleID = 0;
            AnimFloat Opacity = {};
            AnimFloat Scale = {};
            u8 Phase = 0;
            u8 Engaged : 1 = false;
            u8 Suppressed : 1 = false;
            u8 FreshOpen : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Open : 1 = false;
    };

    TooltipResult Tooltip(const SChar* id, const ElementResult& anchor, SString text, const TooltipOptions& options = {});
}