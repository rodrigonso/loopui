#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/animations.h"

namespace UI
{
    enum class CheckState : u8
    {
        Unchecked = 0,
        Checked,
        Indeterminate,
    };

    enum class CheckboxLabelSide : u8
    {
        Left = 0,
        Right
    };

    struct CheckboxOptions : OptionsBase<CheckboxOptions, OptionCap::TextControl>
    {
        Opt<Color> _CheckedColor = {};
        Opt<Color> _UncheckedColor = {};
        CheckboxLabelSide _LabelSide = CheckboxLabelSide::Right;
        TextOptions _Label;
        u8 _Framed : 1 = false;

        CheckboxOptions& CheckedColor(Color c)
        {
            _CheckedColor = c;
            return *this;
        }
        CheckboxOptions& UncheckedColor(Color c)
        {
            _UncheckedColor = c;
            return *this;
        }
        CheckboxOptions& LabelSide(CheckboxLabelSide s)
        {
            _LabelSide = s;
            return *this;
        }
        CheckboxOptions& Label(TextOptions l)
        {
            _Label = l;
            return *this;
        }
        CheckboxOptions& Framed(bool v = true)
        {
            _Framed = v;
            return *this;
        }
    };

    struct CheckboxResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("checkbox");
        struct Data
        {
            Color CheckedColor = {};
            Color UncheckedColor = {};
            u16 BoxSize = 0;
            u16 IconSize = 0;
            CheckState State = CheckState::Unchecked;
            SString Label = {};
            CheckboxLabelSide LabelSide = CheckboxLabelSide::Right;
            AnimColor BackgroundColor = {};
            AnimFloat CheckOpacity = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        u8 Toggled : 1 = false;
    };

    CheckboxResult Checkbox(const SChar* id, bool isChecked, const CheckboxOptions& options = {});
    CheckboxResult Checkbox(const SChar* id, bool isChecked, SString label, const CheckboxOptions& options = {});
    CheckboxResult Checkbox(const SChar* id, CheckState state, const CheckboxOptions& options = {});
    CheckboxResult Checkbox(const SChar* id, CheckState state, SString label, const CheckboxOptions& options = {});
}
