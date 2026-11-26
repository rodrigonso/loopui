#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/animations.h"

namespace UI
{
    enum class CheckboxLabelSide : u8
    {
        Left = 0,
        Right
    };

    struct CheckboxOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(CheckboxOptions)
        S_UI_PLACE_BUILDERS(CheckboxOptions)
        S_UI_SURFACE_BUILDERS(CheckboxOptions)
        S_UI_TEXT_BUILDERS(CheckboxOptions)
        S_UI_INTERACTION_BUILDERS(CheckboxOptions)
        S_UI_SIZE_BUILDERS(CheckboxOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        Opt<Color> _CheckedColor = {};
        Opt<Color> _UncheckedColor = {};
        CheckboxLabelSide _LabelSide = CheckboxLabelSide::Right;
        TextOptions _Label;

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
            bool IsChecked = false;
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
}
