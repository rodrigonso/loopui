#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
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
        bool _Loading = false;
        bool _Toggled = false;
    };

    struct ButtonOptions : OptionsBase<ButtonOptions, OptionCap::Control | OptionCap::Flow | OptionCap::Text, ButtonOptionsData>
    {
        ButtonOptions() = default;
        ButtonOptions(const ButtonOptionsData& data) { static_cast<ButtonOptionsData&>(*this) = data; }

        ButtonOptions& Variant(ButtonVariant v) { _Variant = v; return *this; }
        ButtonOptions& Primary() { _Variant = ButtonVariant::Primary; return *this; }
        ButtonOptions& Secondary() { _Variant = ButtonVariant::Secondary; return *this; }
        ButtonOptions& Ghost() { _Variant = ButtonVariant::Ghost; return *this; }
        ButtonOptions& Danger() { _Variant = ButtonVariant::Danger; return *this; }
        ButtonOptions& Outline() { _Variant = ButtonVariant::Outline; return *this; }
        ButtonOptions& Leading(ButtonAffix p) { _Leading = p; return *this; }
        ButtonOptions& Trailing(ButtonAffix s) { _Trailing = s; return *this; }
        ButtonOptions& Label(TextOptions l) { _Label = l; return *this; }
        ButtonOptions& Action(Input::ActionHandle handle) { _Action = handle; return *this; }
        ButtonOptions& Loading(bool v = true) { _Loading = v; return *this; }
        ButtonOptions& Toggled(bool v = true) { _Toggled = v; return *this; }
    };

    Padding ResolveIconButtonPadding(Icons::Icon icon, const ButtonOptions& options = {});

    u16 IconButtonExtent(Icons::Icon icon, const ButtonOptions& options = {});

    struct ButtonResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("button");
        struct Data
        {
            TextResult::Data LabelText = {};
            SString Label = {};
            Icons::Icon Icon = {};
            ButtonVariant Variant = ButtonVariant::Secondary;
            bool Loading = false;
            bool Toggled = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct IconButtonResult : ButtonResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("iconButton");
    };

    ButtonResult Button(const SChar* id, SString label);
    ButtonResult Button(const SChar* id, SString label, const ButtonOptions& options);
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
