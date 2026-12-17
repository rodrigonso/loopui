#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"
#include "loopui/core/types/sstring.h"

namespace UI::Button
{
    enum class Variant : u8
    {
        None = 0,
        Secondary,
        Primary,
        Ghost,
        Danger,
        Outline,
    };

    struct Affix
    {
        Icons::Icon _AffixIcon = {};
        Opt<Color> _FontColor = {};
        Opt<u16> _FontSize = {};

        Affix& Icon(Icons::Icon i)
        {
            _AffixIcon = i;
            return *this;
        }
        Affix& FontColor(Color c)
        {
            _FontColor = c;
            return *this;
        }
        Affix& FontSize(u16 s)
        {
            _FontSize = s;
            return *this;
        }
    };

    struct OptionsData : ElementOptionsData
    {
        Button::Variant _Variant = Button::Variant::Secondary;
        Affix _Leading;
        Affix _Trailing;
        TextOptions _Label;
        Input::ActionHandle _Action = {};
        bool _Square = false;
        bool _HandlesVerticalArrows = false;
        bool _Loading = false;
        bool _Toggled = false;
    };

    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Flow | OptionCap::Text, OptionsData>
    {
        Options() = default;
        Options(const OptionsData& data) { static_cast<OptionsData&>(*this) = data; }

        Options& Variant(Button::Variant v) { _Variant = v; return *this; }
        Options& Primary() { _Variant = Button::Variant::Primary; return *this; }
        Options& Secondary() { _Variant = Button::Variant::Secondary; return *this; }
        Options& Ghost() { _Variant = Button::Variant::Ghost; return *this; }
        Options& Danger() { _Variant = Button::Variant::Danger; return *this; }
        Options& Outline() { _Variant = Button::Variant::Outline; return *this; }
        Options& Leading(Affix p) { _Leading = p; return *this; }
        Options& Trailing(Affix s) { _Trailing = s; return *this; }
        Options& Label(TextOptions l) { _Label = l; return *this; }
        Options& Action(Input::ActionHandle handle) { _Action = handle; return *this; }
        Options& Loading(bool v = true) { _Loading = v; return *this; }
        Options& Toggled(bool v = true) { _Toggled = v; return *this; }
    };

    Padding ResolveIconPadding(Icons::Icon icon, const Options& options = {});

    u16 IconExtent(Icons::Icon icon, const Options& options = {});

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("button");
        struct Data
        {
            TextResult::Data LabelText = {};
            SString Label = {};
            Icons::Icon Icon = {};
            Button::Variant Variant = Button::Variant::Secondary;
            bool Loading = false;
            bool Toggled = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct IconResult : Result
    {
        static constexpr const SChar* TypeName = LOOPUI_S("iconButton");
    };

    Result Build(const SChar* id, SString label);
    Result Build(const SChar* id, SString label, const Options& options);
    IconResult BuildIcon(const SChar* id, Icons::Icon icon, const Options& options = {});

    Element& Begin(const SChar* id, const Options& options = {},
        const ElementType& type = ElementTypeOf<Result>);
    template <typename TResult>
    Element& Begin(const SChar* id, const Options& options = {})
    {
        return Begin(id, options, ElementTypeOf<TResult>);
    }
    ElementResult End(const ElementType& type);
    template <typename TResult = Result>
    TResult End()
    {
        TResult result = {};
        static_cast<ElementResult&>(result) = End(ElementTypeOf<TResult>);
        return result;
    }
}
