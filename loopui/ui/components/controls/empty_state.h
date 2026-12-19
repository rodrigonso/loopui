#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/renderer/icons/icons.h"

namespace UI::EmptyState
{
    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        Icons::Icon _Icon = {};
        SString _ActionLabel = {};
        TextOptions _Title = {};
        TextOptions _Description = {};

        Options& Icon(Icons::Icon icon)
        {
            _Icon = icon;
            return *this;
        }
        Options& ActionLabel(SString label)
        {
            _ActionLabel = label;
            return *this;
        }
        Options& Title(const TextOptions& options)
        {
            _Title = options;
            return *this;
        }
        Options& Description(const TextOptions& options)
        {
            _Description = options;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("emptyState");
        struct Data
        {
            SString Title = {};
            SString Description = {};
            Icons::Icon Icon = {};
            ComponentSize Size = ComponentSize::Medium;
            SString ActionLabel = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 ActionActivated : 1 = false;
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Result End();

    Result Build(const SChar* id, SString title, SString description, const Options& options = {});
}
