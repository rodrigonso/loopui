#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    struct BreadcrumbItem
    {
        SString Label = {};
        Icons::Icon Icon = {}; // shown before the label, or alone when there is no label
    };

    struct BreadcrumbOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(BreadcrumbOptions)
        S_UI_PLACE_BUILDERS(BreadcrumbOptions)
        S_UI_SURFACE_BUILDERS(BreadcrumbOptions)
        S_UI_TEXT_BUILDERS(BreadcrumbOptions)
        S_UI_INTERACTION_BUILDERS(BreadcrumbOptions)
        S_UI_SIZE_BUILDERS(BreadcrumbOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
    };

    struct BreadcrumbResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("breadcrumb");
        struct Data
        {
            u32 Count = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 Clicked = -1; // index of the item activated this frame, or -1
    };

    struct BreadcrumbItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("breadcrumbItem");
        struct Data
        {
            SString Label = {};
            Icons::Icon Icon = {};
            u32 Index = 0;
            bool Current = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // A path of places separated by chevrons. Every item but the last is a link back to that
    // place; the last is the current one and is not interactive. Labels truncate with an ellipsis
    // when the row runs out of width.
    BreadcrumbResult Breadcrumb(const SChar* id, const BreadcrumbItem* items, u32 count, const BreadcrumbOptions& options = {});
}
