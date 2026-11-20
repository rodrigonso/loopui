#pragma once
#include "loopui/ui/components/button.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI
{
    struct CheckboxButtonOptions : ButtonOptions
    {
        S_UI_BOX_BUILDERS(CheckboxButtonOptions)
        S_UI_PLACE_BUILDERS(CheckboxButtonOptions)
        S_UI_SURFACE_BUILDERS(CheckboxButtonOptions)
        S_UI_DIRECTION_BUILDERS(CheckboxButtonOptions)
        S_UI_ARRANGE_BUILDERS(CheckboxButtonOptions)
        S_UI_TEXT_BUILDERS(CheckboxButtonOptions)
        S_UI_INTERACTION_BUILDERS(CheckboxButtonOptions)
        S_UI_SIZE_BUILDERS(CheckboxButtonOptions)
        Opt<Color> _CheckedColor = {};
        Opt<Color> _UncheckedColor = {};
        TextOptions _Label;

        CheckboxButtonOptions& CheckedColor(Color c)
        {
            _CheckedColor = c;
            return *this;
        }
        CheckboxButtonOptions& UncheckedColor(Color c)
        {
            _UncheckedColor = c;
            return *this;
        }
        CheckboxButtonOptions& Label(TextOptions l)
        {
            _Label = l;
            return *this;
        }

        // Re-declare variant builders so they return the derived type.
        CheckboxButtonOptions& Primary()
        {
            _Variant = ButtonVariant::Primary;
            return *this;
        }
        CheckboxButtonOptions& Secondary()
        {
            _Variant = ButtonVariant::Secondary;
            return *this;
        }
        CheckboxButtonOptions& Ghost()
        {
            _Variant = ButtonVariant::Ghost;
            return *this;
        }
        CheckboxButtonOptions& Danger()
        {
            _Variant = ButtonVariant::Danger;
            return *this;
        }
    };

    struct CheckboxButtonResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("checkboxButton");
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
