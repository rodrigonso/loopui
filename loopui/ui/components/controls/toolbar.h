#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI
{
    struct ToolbarOptions : OptionsBase<ToolbarOptions, OptionCap::Control | OptionCap::Flow>
    {
        ToolbarOptions() = default;
        ToolbarOptions(const ElementOptionsData& options) : OptionsBase(options) {}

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

    struct StatusBarOptions : OptionsBase<StatusBarOptions, OptionCap::Control | OptionCap::Flow>
    {
        StatusBarOptions() = default;
        StatusBarOptions(const ElementOptionsData& options) : OptionsBase(options) {}
    };

    struct StatusBarResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("statusBar");
    };

    Element& BeginStatusBar(const SChar* id, const StatusBarOptions& options = {});
    StatusBarResult EndStatusBar();

    TextResult StatusBarText(const SChar* id, SString text, const TextOptions& options = {});

    struct StatusBarItemOptions : OptionsBase<StatusBarItemOptions, OptionCap::TextControl>
    {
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
