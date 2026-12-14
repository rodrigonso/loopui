#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::Toolbar
{
    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Flow>
    {
        Options() = default;
        Options(const ElementOptionsData& options) : OptionsBase(options) {}

        bool _Framed = false;

        Options& Framed(bool v = true)
        {
            _Framed = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("toolbar");
        struct Data
        {
            bool Framed = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Result End();
    DividerResult Separator(const SChar* id);
    ElementResult Spacer(const SChar* id);
}

namespace UI::StatusBar
{
    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Flow>
    {
        Options() = default;
        Options(const ElementOptionsData& options) : OptionsBase(options) {}
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("statusBar");
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Result End();

    TextResult Text(const SChar* id, SString text, const TextOptions& options = {});

    struct ItemOptions : OptionsBase<ItemOptions, OptionCap::TextControl>
    {
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("statusBarItem");
        struct Data
        {
            SString Label = {};
            Icons::Icon Icon = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& BeginItem(const SChar* id, const ItemOptions& options = {});
    ItemResult EndItem();
    ItemResult BuildItem(const SChar* id, SString label, Icons::Icon icon = {}, const ItemOptions& options = {});
}
