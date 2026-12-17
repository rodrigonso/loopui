#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/core/types/sstring.h"

namespace UI::FormField
{
    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        SString _Label = {};
        SString _HelperText = {};
        SString _Message = {};
        Opt<UI::Size> _LabelWidth = {};
        ValidationState _Status = ValidationState::None;
        u8 _Required : 1 = false;
        u8 _Horizontal : 1 = false;

        Options& Label(SString label)
        {
            _Label = label;
            return *this;
        }
        Options& HelperText(SString text)
        {
            _HelperText = text;
            return *this;
        }
        Options& Message(SString text)
        {
            _Message = text;
            return *this;
        }
        Options& Status(ValidationState status)
        {
            _Status = status;
            return *this;
        }
        Options& Required(bool v = true)
        {
            _Required = v;
            return *this;
        }
        Options& Horizontal(bool v = true)
        {
            _Horizontal = v;
            return *this;
        }
        Options& LabelWidth(UI::Size width)
        {
            _LabelWidth = width;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("formField");
        struct Data
        {
            SString Label = {};
            SString Message = {};
            ValidationState Status = ValidationState::None;
            ComponentSize Size = ComponentSize::Medium;
            u8 Step = 0;
            bool Required = false;
            bool Horizontal = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Element& BeginMessage();
    void EndMessage();
    Result End();
}
