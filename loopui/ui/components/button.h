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

    struct ButtonAffix
    {
        Icons::Icon _AffixIcon = {};
        Opt<Color> _FontColor = {};
        Opt<u16> _FontSize = {};

        ButtonAffix& Icon(Icons::Icon i)
        {
            _AffixIcon = i;
            return *this;
        }
        ButtonAffix& FontColor(Color c)
        {
            _FontColor = c;
            return *this;
        }
        ButtonAffix& FontSize(u16 s)
        {
            _FontSize = s;
            return *this;
        }
    };

    struct ButtonOptionsData : ElementOptionsData
    {
        ButtonVariant _Variant = ButtonVariant::Secondary;
        ButtonAffix _Leading;
        ButtonAffix _Trailing;
        TextOptions _Label;
        Input::ActionHandle _Action = {};
        bool _Square = false;
    };

    template <typename Derived>
    struct ButtonOptionsBase : OptionsBase<Derived, OptionCap::Control | OptionCap::Flow | OptionCap::Text, ButtonOptionsData>
    {
        Derived& Variant(ButtonVariant v) { this->_Variant = v; return static_cast<Derived&>(*this); }
        Derived& Primary() { this->_Variant = ButtonVariant::Primary; return static_cast<Derived&>(*this); }
        Derived& Secondary() { this->_Variant = ButtonVariant::Secondary; return static_cast<Derived&>(*this); }
        Derived& Ghost() { this->_Variant = ButtonVariant::Ghost; return static_cast<Derived&>(*this); }
        Derived& Danger() { this->_Variant = ButtonVariant::Danger; return static_cast<Derived&>(*this); }
        Derived& Outline() { this->_Variant = ButtonVariant::Outline; return static_cast<Derived&>(*this); }
        Derived& Leading(ButtonAffix p) { this->_Leading = p; return static_cast<Derived&>(*this); }
        Derived& Trailing(ButtonAffix s) { this->_Trailing = s; return static_cast<Derived&>(*this); }
        Derived& Label(TextOptions l) { this->_Label = l; return static_cast<Derived&>(*this); }
        Derived& Action(Input::ActionHandle handle) { this->_Action = handle; return static_cast<Derived&>(*this); }
    };

    struct ButtonOptions : ButtonOptionsBase<ButtonOptions>
    {
        ButtonOptions() = default;
        ButtonOptions(const ButtonOptionsData& data) { static_cast<ButtonOptionsData&>(*this) = data; }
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
