#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    struct FormFieldOptions : OptionsBase<FormFieldOptions, OptionCap::Control>
    {
        SString _Label = {};
        SString _HelperText = {};
        SString _Message = {};
        Opt<UI::Size> _LabelWidth = {};
        ValidationState _Status = ValidationState::None;
        u8 _Required : 1 = false;
        u8 _Horizontal : 1 = false;

        FormFieldOptions& Label(SString label)
        {
            _Label = label;
            return *this;
        }
        FormFieldOptions& HelperText(SString text)
        {
            _HelperText = text;
            return *this;
        }
        FormFieldOptions& Message(SString text)
        {
            _Message = text;
            return *this;
        }
        FormFieldOptions& Status(ValidationState status)
        {
            _Status = status;
            return *this;
        }
        FormFieldOptions& Required(bool v = true)
        {
            _Required = v;
            return *this;
        }
        FormFieldOptions& Horizontal(bool v = true)
        {
            _Horizontal = v;
            return *this;
        }
        FormFieldOptions& LabelWidth(UI::Size width)
        {
            _LabelWidth = width;
            return *this;
        }
    };

    struct FormFieldResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("formField");
        struct Data
        {
            SString Label = {};
            SString Message = {};
            ValidationState Status = ValidationState::None;
            bool Required = false;
            bool Horizontal = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& BeginFormField(const SChar* id, const FormFieldOptions& options = {});
    FormFieldResult EndFormField();
}
