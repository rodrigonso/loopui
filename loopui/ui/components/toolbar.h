#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/text/text.h"

namespace UI
{
    struct ToolbarOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(ToolbarOptions)
        S_UI_PLACE_BUILDERS(ToolbarOptions)
        S_UI_SURFACE_BUILDERS(ToolbarOptions)
        S_UI_DIRECTION_BUILDERS(ToolbarOptions)
        S_UI_ARRANGE_BUILDERS(ToolbarOptions)
        S_UI_INTERACTION_BUILDERS(ToolbarOptions)
        S_UI_SIZE_BUILDERS(ToolbarOptions)

        ToolbarOptions() = default;
        ToolbarOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }

        bool _Framed = false;

        ToolbarOptions& Framed(bool v = true)
        {
            _Framed = v;
            return *this;
        }
    };

    struct ToolbarResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("toolbar");
        struct Data
        {
            bool Framed = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& BeginToolbar(const SChar* id, const ToolbarOptions& options = {});
    ToolbarResult EndToolbar();
    DividerResult ToolbarSeparator(const SChar* id);
    ElementResult ToolbarSpacer(const SChar* id);

    struct StatusBarOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(StatusBarOptions)
        S_UI_PLACE_BUILDERS(StatusBarOptions)
        S_UI_SURFACE_BUILDERS(StatusBarOptions)
        S_UI_DIRECTION_BUILDERS(StatusBarOptions)
        S_UI_ARRANGE_BUILDERS(StatusBarOptions)
        S_UI_INTERACTION_BUILDERS(StatusBarOptions)
        S_UI_SIZE_BUILDERS(StatusBarOptions)

        StatusBarOptions() = default;
        StatusBarOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }
    };

    struct StatusBarResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("statusBar");
    };

    Element& BeginStatusBar(const SChar* id, const StatusBarOptions& options = {});
    StatusBarResult EndStatusBar();

    TextResult StatusBarText(const SChar* id, SString text, const TextOptions& options = {});

    struct StatusBarItemOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(StatusBarItemOptions)
        S_UI_PLACE_BUILDERS(StatusBarItemOptions)
        S_UI_SURFACE_BUILDERS(StatusBarItemOptions)
        S_UI_TEXT_BUILDERS(StatusBarItemOptions)
        S_UI_INTERACTION_BUILDERS(StatusBarItemOptions)
        S_UI_SIZE_BUILDERS(StatusBarItemOptions)
        S_UI_NO_FLOW_BUILDERS
    };

    struct StatusBarItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("statusBarItem");
        struct Data
        {
            SString Label = {};
            Icons::Icon Icon = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    StatusBarItemResult StatusBarItem(const SChar* id, SString label, Icons::Icon icon = {}, const StatusBarItemOptions& options = {});
}
