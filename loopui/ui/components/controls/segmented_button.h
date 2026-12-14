#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::SegmentedButton
{
    struct Item
    {
        SString Label = {};
        Icons::Icon Icon = {};
        bool Disabled = false;
    };

    struct Options : OptionsBase<Options, OptionCap::TextControl>
    {
        Opt<Color> _ActiveBgColor = {};
        Opt<Color> _ActiveFontColor = {};
        Opt<Color> _InactiveFontColor = {};

        Options& ActiveBgColor(Color c)
        {
            _ActiveBgColor = c;
            return *this;
        }
        Options& ActiveFontColor(Color c)
        {
            _ActiveFontColor = c;
            return *this;
        }
        Options& InactiveFontColor(Color c)
        {
            _InactiveFontColor = c;
            return *this;
        }
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("segmentedItem");
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("segmentedButton");
        struct Data
        {
            Item* Items = nullptr;
            u32 Count = 0;
            i32 ActiveIndex = -1;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        i32 ClickedIndex = -1;
    };

    Result Build(const SChar* id, Item* items, u32 count, i32 activeIndex,
        const Options& options = {});

    Result BuildMulti(const SChar* id, Item* items, u32 count, const bool* selected,
        const Options& options = {});
}
