#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI::RadioGroup
{
    struct Item
    {
        SString Label = {};
        bool Disabled = false;
        SString Description = {};
    };

    struct Options : OptionsBase<Options, OptionCap::TextControl | OptionCap::Flow>
    {
        Opt<Color> _SelectedColor = {};

        Options& SelectedColor(Color c)
        {
            _SelectedColor = c;
            return *this;
        }
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("radioItem");
        struct Data
        {
            SString Label = {};
            SString Description = {};
            Color SelectedColor = {};
            ElementID Group = {};
            u16 CircleSize = 0;
            u8 Selected : 1 = false;
            u8 Cursor : 1 = false;
            Animation::Color Fill = {};
            Animation::Float Dot = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct BuildFrame;

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("radioGroup");
        struct Data
        {
            SString Value = {};
            i32 Selected = -1;
            i32 Cursor = -1;
            u32 Count = 0;
            BuildFrame* Frame = nullptr;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        i32 Selected = -1;
        u8 Changed : 1 = false;
    };

    Element& Begin(const SChar* id, const Item* items, u32 count, i32 selected, const Options& options = {});
    Element& BeginItem(u32 index);
    ItemResult EndItem();
    ItemResult BuildItem(u32 index);
    Result End();

    Result Build(const SChar* id, const Item* items, u32 count, i32 selected, const Options& options = {});
}