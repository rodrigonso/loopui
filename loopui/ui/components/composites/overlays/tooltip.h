#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI::Tooltip
{
    enum class Placement : u8
    {
        Bottom = 0,
        Top,
        Right,
        Left
    };

    inline constexpr u32 TooltipDelayMs = 500;

    struct Options : OptionsBase<Options, OptionCap::Text | OptionCap::Box | OptionCap::Surface | OptionCap::Interaction>
    {
        Tooltip::Placement _Placement = Tooltip::Placement::Bottom;
        Opt<u32> _DelayMs = {};

        Options& Placement(Tooltip::Placement p)
        {
            _Placement = p;
            return *this;
        }
        Options& Top() { return Placement(Tooltip::Placement::Top); }
        Options& Bottom() { return Placement(Tooltip::Placement::Bottom); }
        Options& Left() { return Placement(Tooltip::Placement::Left); }
        Options& Right() { return Placement(Tooltip::Placement::Right); }
        Options& Delay(u32 ms)
        {
            _DelayMs = ms;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("tooltip");
        struct Data
        {
            SString Text = {};
            Tooltip::Placement Placement = Tooltip::Placement::Bottom;
            bool Open = false;

            u64 EngagedAtUs = 0;
            ElementID BubbleID = {};
            Animation::Float Presence = {};
            u8 Phase = 0;
            u8 Engaged : 1 = false;
            u8 Suppressed : 1 = false;
            u8 FreshOpen : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Open : 1 = false;
    };

    void Begin(const SChar* id, const ElementResult& anchor, const Options& options = {});
    bool AcceptsContent();
    Result End();

    Result Build(const SChar* id, const ElementResult& anchor, SString text, const Options& options = {});
}
