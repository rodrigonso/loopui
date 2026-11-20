#include "loopui/pch.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/badge.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/text/text_internal.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        Chrome::Emphasis EmphasisOf(ButtonVariant variant)
        {
            switch (variant)
            {
            case ButtonVariant::Primary: return Chrome::Emphasis::Accent;
            case ButtonVariant::Danger: return Chrome::Emphasis::Danger;
            case ButtonVariant::Outline: return Chrome::Emphasis::Outline;
            case ButtonVariant::Ghost: return Chrome::Emphasis::Quiet;
            default: return Chrome::Emphasis::Neutral;
            }
        }

        // The variant's paint. A caller's background takes the fill, and the label follows it;
        // under None the caller owns the fill outright.
        Chrome::Paint ResolvePaint(const ButtonOptions& options)
        {
            Chrome::Paint paint = Chrome::FillFor(EmphasisOf(options._Variant));
            if (options._Variant == ButtonVariant::None) paint.Fill = {};
            if (options.Style.BackgroundColor)
            {
                paint.Fill = *options.Style.BackgroundColor;
                paint.Content = Chrome::ContentOn(paint.Fill);
            }
            return paint;
        }

        // The chord the action would actually fire on, not the one it shipped with. An action
        // whose bindings the user cleared shows no badge rather than a stale one.
        Opt<::Input::KeyChord> ResolveShortcut(const ButtonOptions& options)
        {
            if (!options._Action) return {};

            Input::BindingView bindings = Input::GetBindings(options._Action);
            if (bindings.Count == 0) return {};

            return bindings.Items[0].Chord;
        }

        // A label-only button measures and draws its label itself rather than building a Text child
        // for it, and places it where the lone child would have been arranged. That child was sized
        // to its content along the row, so a label wider than the button spills past it.
        Size32 MeasureLabelButton(LayoutNode* node, Constraints constraints)
        {
            constraints.MaxWidth = SizeUnbounded;
            return TextInternal::MeasureLabel(node, &AsElement(node)->DataAs<ButtonResult>().LabelText, constraints);
        }

        // JustifyContent and AlignItems both place a lone child with Start, End or Center.
        template <typename TAlign> i32 AlignedOffset(i32 free, TAlign align) { return align == TAlign::End ? free : align == TAlign::Center ? free / 2 : 0; }

        void RenderLabelButton(Element* button)
        {
            DefaultRenderBackground(button);
            TextResult::Data& label = button->DataAs<ButtonResult>().LabelText;
            const Rect32 content = button->Geometry.ContentRect;
            const i32 cw = max(0, content.Right - content.Left), ch = max(0, content.Bottom - content.Top);
            const i32 w = label.Metrics.LineBox.Width, h = min((i32)label.Metrics.LineBox.Height, ch);
            const i32 x = content.Left + AlignedOffset(max(0, cw - w), button->Layout.JustifyContent);
            const i32 y = content.Top + AlignedOffset(ch - h, button->Layout.AlignItems);
            TextInternal::DrawLabel(&label, { x, y, x + w, y + h });
            // The label is drawn at its full width, so what the harness reports is the spill past the
            // button, which a Text child would have flagged as overflow.
            label.Truncated = w > cw;
        }
    } // namespace

    Json::Value ButtonResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        constexpr const SChar* variants[] = { S("none"), S("secondary"), S("primary"), S("ghost"), S("danger"), S("outline") };
        Json::ObjectSet(arena, &value, S("variant"), Json::MakeString(arena, variants[(u8)data.Variant]));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        Json::ObjectSet(arena, &value, S("truncated"), Json::MakeBool(data.LabelText.Truncated));
        return value;
    }

    Element& BeginButton(const SChar* id, const ButtonOptions& options, const ElementType& type)
    {
        ComponentSize size = EffectiveComponentSize(options._Size);
        ComponentMetrics metrics = GetComponentMetrics(size);
        const Chrome::Paint paint = ResolvePaint(options);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Padding(metrics.Insets)
                                      .Gap(metrics.Gap)
                                      .Border(ControlBorder())
                                      .BorderColor(paint.Outline)
                                      .Row()
                                      .JustifyContent(JustifyContent::Center)
                                      .AlignItems(AlignItems::Center)
                                      .BorderRadius(BorderRadius(ControlCornerRadius(size)))
                                      .KeyboardFocusable();

        // Only a button that sizes itself to its content gets the floor. A caller that states a
        // Height has taken the box over — the tree's chevron is Height(SizeFill()) inside a row
        // it must not exceed — and a floor would fight it. A square button is excluded because
        // the floor moves one axis and would leave it a rectangle.
        if (!options._Square && !options.Layout.Height.Set)
        {
            defaults.Layout.MinHeight = ControlMinHeight(size, options.Layout.Border.Or(ControlBorder()));
        }

        ElementOptions co = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);

        co.Style.BackgroundColor = paint.Fill;
        co.Behavior.MouseClickable = co.Behavior.MouseClickable.Or(true);
        co.Behavior.Hoverable = co.Behavior.Hoverable.Or(true);
        co.Style.Cursor = Cursor::Hand;

        Element& element = BeginContainer(id, co, type);
        if (element.Is<ButtonResult>()) element.DataAs<ButtonResult>() = { {}, options._Variant, {} };
        if (element.Is<IconButtonResult>()) element.DataAs<IconButtonResult>() = { {}, options._Variant, {} };
        return element;
    }

    ElementResult EndButton() { return EndContainer(); }

    ButtonResult Button(const SChar* id, SString label, const ButtonOptions& options)
    {
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const Opt<::Input::KeyChord> shortcut = ResolveShortcut(options);

        Element& button = BeginButton(id, options);
        ButtonResult::Data& data = button.DataAs<ButtonResult>();
        data.Label = CopyFrameString(label);

        const Color partColor = options.Text.FontColor.Or(ResolvePaint(options).Content);
        TextOptions textOpts = TextOptions::Of(options, options._Label);
        textOpts.Text.FontColor = options._Label.Text.FontColor.Or(partColor);
        textOpts.Text.FontSize = options._Label.Text.FontSize.Or(fontSize);

        // Only a lone label the button can place exactly where a Text child would have been arranged.
        const LayoutSpec& layout = button.Layout;
        const bool loneLabel = !options._Leading._AffixIcon && !options._Trailing._AffixIcon && !shortcut && OnlyText(options._Label) &&
                               textOpts.Text.Overflow.Or(Renderer::TextOverflow::Hidden) == Renderer::TextOverflow::Hidden;
        const bool simpleLayout = layout.Direction == FlexDirection::Row && !layout.Reverse && layout.JustifyContent <= JustifyContent::Center && layout.AlignItems <= AlignItems::Center &&
                                  layout.AlignContent == AlignContent::Stretch && (layout.Overflow == Overflow::Visible || layout.Overflow == Overflow::Hidden);
        if (loneLabel && simpleLayout && !options.Style.RenderBackground && !options.Style.MeasureContent && TextInternal::PrepareLabel(&data.LabelText, data.Label, textOpts))
        {
            button.Style.RenderBackground = RenderLabelButton;
            button.Measure = MeasureLabelButton;
        }
        else
        {
            if (options._Leading._AffixIcon)
            {
                Icon(S("__leading"), options._Leading._AffixIcon, IconOptions{}
                                                      .FontColor(options._Leading.Text.FontColor.Or(partColor))
                                                      .FontSize(options._Leading.Text.FontSize.Or(fontSize)));
            }

            Text(S("__label"), label, TextOptions(textOpts).TextWrap(textOpts.Text.Wrapping.Or(TextWrap::NoWrap)));

            if (options._Trailing._AffixIcon)
            {
                Icon(S("__trailing"), options._Trailing._AffixIcon, IconOptions{}
                                                       .FontColor(options._Trailing.Text.FontColor.Or(partColor))
                                                       .FontSize(options._Trailing.Text.FontSize.Or(fontSize)));
            }

            if (shortcut)
            {
                // An auto margin rather than a flexible label: a content-sized button has no
                // free space for the badge to be pushed into, and auto margins resolve at
                // arrange time, after a stretched button has been given its width.
                HotKeyBadge(S("__shortcut"), *shortcut, BadgeOptions{}.Margin(Margin(0, 0, 0, MarginAuto)).Small());
            }
        }
        return MakeResult<ButtonResult>(EndButton());
    }

    u16 SquareIconInset(u16 side, u16 iconWidth) { return side > iconWidth ? (u16)((side - iconWidth) / 2u) : (u16)0; }

    Padding SquareIconPadding(u16 iconWidth, u16 iconHeight, u16 padV)
    {
        u16 side = (u16)(iconHeight + 2u * padV);
        if (side <= iconWidth) return Padding(padV, padV, padV, padV);

        u16 padLeft = SquareIconInset(side, iconWidth);
        return Padding(padV, (u16)(side - iconWidth - padLeft), padV, padLeft);
    }

    Padding FitAffixPadding(u16 iconWidth, u16 iconHeight, u16 preferredPadV, u16 contentBox)
    {
        u16 occupied = (u16)(iconHeight + c_controlBorderFrame);
        u16 padV = contentBox > occupied ? min(preferredPadV, (u16)((contentBox - occupied) / 2u)) : (u16)0;
        return SquareIconPadding(iconWidth, iconHeight, padV);
    }

    Padding ResolveIconButtonPadding(Icons::Icon icon, const ButtonOptions& options)
    {
        if (options.Layout.Padding) return *options.Layout.Padding;

        ComponentSize specSize = EffectiveComponentSize(options._Size);
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        u16 padV = ComponentPadding(specSize).Top;

        Renderer::InlineMetrics iconMetrics = Renderer::MeasureIcon(icon, fontSize);
        return SquareIconPadding(iconMetrics.Natural.Width, iconMetrics.LineBox.Height, padV);
    }

    // The height an IconButton actually renders at, for a caller that must reserve space before
    // the button exists. Includes the border frame BeginButton applies: without it this reports
    // two pixels short, and a row sized from it squeezes the very button it was measuring.
    u16 IconButtonExtent(Icons::Icon icon, const ButtonOptions& options)
    {
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        Padding padding = ResolveIconButtonPadding(icon, options);
        Renderer::InlineMetrics metrics = Renderer::MeasureIcon(icon, fontSize);

        // SquareIconPadding already makes these agree; the max also covers a caller-supplied
        // Layout.Padding, which ResolveIconButtonPadding passes through untouched.
        u16 width = (u16)(metrics.Natural.Width + padding.Left + padding.Right + c_controlBorderFrame);
        u16 height = (u16)(metrics.LineBox.Height + padding.Top + padding.Bottom + c_controlBorderFrame);
        return max(width, height);
    }

    IconButtonResult IconButton(const SChar* id, Icons::Icon icon, const ButtonOptions& options)
    {
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        ButtonOptions ico = options;
        ico.Layout.Padding = ResolveIconButtonPadding(icon, options);
        ico._Square = true;

        Element& button = BeginButton<IconButtonResult>(id, ico);
        button.DataAs<IconButtonResult>().Icon = icon;
        {
            Color iconColor = options.Text.FontColor.Or(ResolvePaint(options).Content);
            Icon(S("__icon"), icon, IconOptions{}.FontColor(iconColor).FontSize(fontSize));
        }
        return MakeResult<IconButtonResult>(EndButton());
    }
}
