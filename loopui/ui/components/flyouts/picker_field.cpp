#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/picker_field.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/chrome.h"

namespace UI::PickerField
{
    ButtonOptions TriggerOptions(const ElementOptions& options, ComponentSize size, FieldStyle style, Size defaultWidth)
    {
        ButtonOptions trigger = {};
        static_cast<ElementOptions&>(trigger) = MergeElementOptions(options, Chrome::FieldFrame(size, style));
        trigger.Layout.Width = options.Layout.Width.Or(defaultWidth);
        trigger._Variant = ButtonVariant::Ghost;
        return trigger;
    }

    u16 FontSize(const ElementOptions& options) { return options.Text.FontSize.Or((u16)Theme::FontSize()); }

    Color TextColor(const ElementOptions& options, const Element& trigger)
    {
        return options.Text.FontColor.Or(Chrome::ContentOn(trigger.Style.BackgroundColor));
    }

    void Label(SString text, u16 fontSize, Color color)
    {
        Text(S("__label"), text, TextOptions{}.Width(SizeFill()).FlexGrow(1).FontSize(fontSize).FontColor(color).TextWrap(TextWrap::NoWrap));
    }

    void TrailingIcon(IconId icon, u16 fontSize)
    {
        Icon(S("__icon"), icon, IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize));
    }

    FlyoutCore::Params FlyoutParams(const ElementResult& trigger, FlyoutCore::Anchor anchor)
    {
        FlyoutCore::Params params = {};
        params.AnchorRect = FlyoutCore::ScreenRect(trigger.Box);
        params.Anchor = anchor;
        params.Gap = Theme::Sp(Theme::Spacing::XS);
        params.ViewportInset = Theme::Sp(Theme::Spacing::S);
        return params;
    }

    void BeginFlyout(const SChar* id, FlyoutCore::State* core, const FlyoutCore::Params& params, ComponentSize size, u16 padding)
    {
        const FlyoutCore::Options options = FlyoutCore::SurfaceDefaults(size).Padding(Padding(Theme::Sp(padding)));
        FlyoutCore::BeginBuild(FlyoutCore::SuffixedID(id, S("_flyout")), core, params, options);
    }
}
