#include "loopui/pch.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::PickerCore
{
    ButtonOptions TriggerOptions(const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth, ValidationState status)
    {
        ButtonOptions trigger = {};
        static_cast<ElementOptionsData&>(trigger) = MergeElementOptions(options, Chrome::FieldFrame(size, style, status));
        trigger.Layout.Width = options.Layout.Width.Or(defaultWidth);
        trigger._Variant = ButtonVariant::Ghost;
        return trigger;
    }

    u16 FontSize(const ElementOptionsData& options) { return options.Text.FontSize.Or((u16)Theme::FontSize()); }

    Color TextColor(const ElementOptionsData& options, const Element& trigger)
    {
        return options.Text.FontColor.Or(Chrome::ContentOn(trigger.Style.BackgroundColor));
    }

    void Label(SString text, u16 fontSize, Color color, const ElementOptions& options)
    {
        Text(S("__label"), text,
            TextOptions::Of(options)
                .Width(SizeFill())
                .FlexGrow(1)
                .FontSize(fontSize)
                .FontColor(color)
                .TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis))
                .TextWrap(TextWrap::NoWrap));
    }

    void Placeholder(SString text, u16 fontSize) { Label(CopyFrameString(text), fontSize, Theme::GetColor(Theme::ColorToken::TextMuted)); }

    void TrailingIcon(IconId icon, u16 fontSize)
    {
        Icon(S("__icon"), icon, IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize).FlexShrink(0));
    }

    bool ClearButton(u16 fontSize)
    {
        return IconButton(S("__clear"), IconId::Clear,
            ButtonOptions{}
                .Ghost()
                .Padding(Padding(0))
                .Border(Border(0))
                .FontSize(fontSize)
                .FontColor(Chrome::FieldAffixColor())
                .FlexShrink(0)
                .KeyboardFocusable(false))
            .Activated();
    }

    Overlay::FlyoutParams FlyoutParams(const Element* trigger, Overlay::Anchor anchor)
    {
        Overlay::FlyoutParams params = {};
        params.AnchorRect = Overlay::ScreenRect(trigger);
        params.Anchor = anchor;
        params.Gap = Sp(Theme::Spacing::XS);
        params.ViewportInset = Sp(Theme::Spacing::S);
        return params;
    }

    void BeginFlyout(const SChar* id, Overlay::FlyoutState* core, const Overlay::FlyoutParams& params, ComponentSize size, u16 padding)
    {
        const Overlay::FlyoutOptions options = Overlay::SurfaceDefaults(size).Padding(Padding(Sp(padding)));
        Overlay::BeginFlyout(Overlay::SuffixedID(id, S("_flyout")), core, params, options);
    }

    Toggle TakeToggle(const ElementResult& trigger, Overlay::FlyoutState* core, bool disabled)
    {
        if (disabled)
        {
            const bool showing = Overlay::IsShowing(core);
            Overlay::Close(core);
            return showing ? Toggle::Closed : Toggle::None;
        }
        if (!trigger.Activated()) return Toggle::None;
        if (Overlay::IsShowing(core))
        {
            Overlay::Close(core);
            return Toggle::Closed;
        }
        return Toggle::Opened;
    }

    bool TakeClear(const ElementResult& trigger, bool required, bool hasValue)
    {
        return !required && hasValue && trigger.DeletePressed();
    }

    Ending ResolveEnding(const Overlay::FlyoutState* core, Toggle toggle, bool commit, bool cancel)
    {
        if (commit) return Ending::Commit;
        if (cancel || Overlay::WasCancelled(core)) return Ending::Cancel;
        if (toggle == Toggle::Closed || Overlay::WasDismissed(core)) return Ending::Dismiss;
        return Ending::None;
    }
}
