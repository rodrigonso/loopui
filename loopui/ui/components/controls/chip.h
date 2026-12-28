#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/renderer/icons/icons.h"

namespace UI::Chip
{
    struct Options : OptionsBase<Options, OptionCap::TextControl>
    {
        Icons::Icon _Icon = {};
        u8 _Removable : 1 = false;
        u8 _Selectable : 1 = false;

        Options& Icon(Icons::Icon i)
        {
            _Icon = i;
            return *this;
        }
        Options& Removable(bool v = true)
        {
            _Removable = v;
            return *this;
        }
        Options& Selectable(bool selected)
        {
            _Selectable = true;
            Behavior.Selected = selected;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("chip");
        struct Data
        {
            ComponentSize Size = ComponentSize::Medium;
            SString Label = {};
            Icons::Icon Icon = {};
            bool Selectable = false;
            bool Selected = false;
            bool Removable = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Removed : 1 = false;
        u8 Toggled : 1 = false;
        u8 Selected : 1 = false;
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Result End();

    Result Build(const SChar* id, SString label, const Options& options = {});

    Size Height(Opt<ComponentSize> size = {});
}
