#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/input/actions.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    enum class ButtonVariant : u8
    {
        None = 0,
        Secondary,
        Primary,
        Ghost,
        Danger,
        Outline,
    };

    struct ButtonAffix : ElementOptions
    {
        S_UI_NO_FACE_BUILDERS
        S_UI_NO_PARAGRAPH_BUILDERS
        S_UI_BOX_BUILDERS(ButtonAffix)
        S_UI_PLACE_BUILDERS(ButtonAffix)
        S_UI_SURFACE_BUILDERS(ButtonAffix)
        S_UI_GLYPH_BUILDERS(ButtonAffix)
        S_UI_INTERACTION_BUILDERS(ButtonAffix)
        S_UI_SIZE_BUILDERS(ButtonAffix)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        Icons::Icon _AffixIcon = {};

        ButtonAffix& Icon(Icons::Icon i)
        {
            _AffixIcon = i;
            return *this;
        }
    };

    struct ButtonOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(ButtonOptions)
        S_UI_PLACE_BUILDERS(ButtonOptions)
        S_UI_SURFACE_BUILDERS(ButtonOptions)
        S_UI_DIRECTION_BUILDERS(ButtonOptions)
        S_UI_ARRANGE_BUILDERS(ButtonOptions)
        S_UI_TEXT_BUILDERS(ButtonOptions)
        S_UI_INTERACTION_BUILDERS(ButtonOptions)
        S_UI_SIZE_BUILDERS(ButtonOptions)
        ButtonVariant _Variant = ButtonVariant::Secondary;
        ButtonAffix _Leading;
        ButtonAffix _Trailing;
        TextOptions _Label;
        Input::ActionHandle _Action = {};

        bool _Square = false;

        ButtonOptions& Variant(ButtonVariant v)
        {
            _Variant = v;
            return *this;
        }
        ButtonOptions& Primary()
        {
            _Variant = ButtonVariant::Primary;
            return *this;
        }
        ButtonOptions& Secondary()
        {
            _Variant = ButtonVariant::Secondary;
            return *this;
        }
        ButtonOptions& Ghost()
        {
            _Variant = ButtonVariant::Ghost;
            return *this;
        }
        ButtonOptions& Danger()
        {
            _Variant = ButtonVariant::Danger;
            return *this;
        }
        ButtonOptions& Outline()
        {
            _Variant = ButtonVariant::Outline;
            return *this;
        }
        ButtonOptions& Leading(ButtonAffix p)
        {
            _Leading = p;
            return *this;
        }
        ButtonOptions& Trailing(ButtonAffix s)
        {
            _Trailing = s;
            return *this;
        }
        ButtonOptions& Label(TextOptions l)
        {
            _Label = l;
            return *this;
        }

        ButtonOptions& Action(Input::ActionHandle handle)
        {
            _Action = handle;
            return *this;
        }
    };

    u16 SquareIconInset(u16 side, u16 iconWidth);
    Padding SquareIconPadding(u16 iconWidth, u16 iconHeight, u16 padV);

    Padding FitAffixPadding(u16 iconWidth, u16 iconHeight, u16 preferredPadV, u16 contentBox);

    Padding ResolveIconButtonPadding(Icons::Icon icon, const ButtonOptions& options = {});

    u16 IconButtonExtent(Icons::Icon icon, const ButtonOptions& options = {});

    struct ButtonResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("button");
        struct Data
        {
            SString Label = {};
            ButtonVariant Variant = ButtonVariant::Secondary;
            Icons::Icon Icon = {};
            TextResult::Data LabelText = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct IconButtonResult : ButtonResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("iconButton");
    };

    ButtonResult Button(const SChar* id, SString label, const ButtonOptions& options = {});
    IconButtonResult IconButton(const SChar* id, Icons::Icon icon, const ButtonOptions& options = {});

    Element& BeginButton(const SChar* id, const ButtonOptions& options = {},
        const ElementType& type = ElementTypeOf<ButtonResult>);
    template <typename TResult>
    Element& BeginButton(const SChar* id, const ButtonOptions& options = {})
    {
        return BeginButton(id, options, ElementTypeOf<TResult>);
    }
    ElementResult EndButton();
}
