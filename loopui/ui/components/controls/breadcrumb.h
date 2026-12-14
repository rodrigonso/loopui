#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI::Breadcrumb
{
    struct Item
    {
        SString Label = {};
        Icons::Icon Icon = {};
    };

    struct Options : OptionsBase<Options, OptionCap::TextControl>
    {
        Icons::Icon _Separator = {};
        u32 _MaxItems = 0;

        Options& Separator(Icons::Icon icon)
        {
            _Separator = icon;
            return *this;
        }
        Options& MaxItems(u32 maxVisible)
        {
            _MaxItems = maxVisible;
            return *this;
        }
    };

    struct BuildFrame;

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("breadcrumb");
        struct Data
        {
            u32 Count = 0;
            u32 CollapsedCount = 0;
            BuildFrame* Frame = nullptr;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 Clicked = -1;
        bool OverflowClicked = false;
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("breadcrumbItem");
        struct Data
        {
            SString Label = {};
            Icons::Icon Icon = {};
            u32 Index = 0;
            bool Current = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, const Item* items, u32 count, const Options& options = {});
    u32 VisibleItemCount();
    u32 VisibleItemIndex(u32 visibleIndex);
    Element& BeginItem(u32 index);
    ItemResult EndItem();
    ItemResult BuildItem(u32 index);
    Result End();

    Result Build(const SChar* id, const Item* items, u32 count, const Options& options = {});
}
