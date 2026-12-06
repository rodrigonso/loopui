#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    struct BreadcrumbItem
    {
        SString Label = {};
        Icons::Icon Icon = {};
    };

    struct BreadcrumbOptions : OptionsBase<BreadcrumbOptions, OptionCap::TextControl>
    {
    };

    struct BreadcrumbResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("breadcrumb");
        struct Data
        {
            u32 Count = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 Clicked = -1;
    };

    struct BreadcrumbItemResult : ElementResult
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

    BreadcrumbResult Breadcrumb(const SChar* id, const BreadcrumbItem* items, u32 count, const BreadcrumbOptions& options = {});
}
