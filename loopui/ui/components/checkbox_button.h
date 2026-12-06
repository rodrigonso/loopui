#pragma once
#include "loopui/ui/components/button.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI
{
    struct CheckboxButtonOptions : ButtonOptionsBase<CheckboxButtonOptions>
    {
        Opt<Color> _CheckedColor = {};
        Opt<Color> _UncheckedColor = {};

        CheckboxButtonOptions& CheckedColor(Color c) { _CheckedColor = c; return *this; }
        CheckboxButtonOptions& UncheckedColor(Color c) { _UncheckedColor = c; return *this; }
    };

    struct CheckboxButtonResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("checkboxButton");
        struct Data
        {
            Color CheckedColor = {};
            Color UncheckedColor = {};
            u16 BoxSize = 0;
            u16 IconSize = 0;
            u16 BorderRadius = 0;
            bool IsChecked = false;
            SString Label = {};
            AnimColor BackgroundColor = {};
            AnimFloat CheckOpacity = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        u8 Toggled : 1 = false;
    };

    CheckboxButtonResult CheckboxButton(const SChar* id, bool isChecked, SString label, const CheckboxButtonOptions& options = {});
}
