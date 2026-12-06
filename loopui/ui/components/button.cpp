#include "loopui/pch.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/input/actions.h"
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

        Opt<::Input::KeyChord> ResolveShortcut(const ButtonOptions& options)
        {
            if (!options._Action) return {};

            Input::BindingView bindings = Input::GetBindings(options._Action);
            if (bindings.Count == 0) return {};

            return bindings.Items[0].Chord;
        }

        Size32 MeasureLabelButton(LayoutNode* node, Constraints constraints)
        {
            constraints.MaxWidth = SizeUnbounded;
            return TextInternal::MeasureLabel(node, &AsElement(node)->DataAs<ButtonResult>().LabelText, constraints);
        }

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
            label.Truncated = w > cw;
        }
        Element& BeginButtonWithPaint(const SChar* id, const ButtonOptions& options, const ElementType& type, const Chrome::Paint& paint)
        {
            ComponentSize size = EffectiveComponentSize(options._Size);
            ComponentMetrics metrics = GetComponentMetrics(size);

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
    }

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
        return BeginButtonWithPaint(id, options, type, ResolvePaint(options));
    }

    ElementResult EndButton() { return EndContainer(); }

    ButtonResult Button(const SChar* id, SString label, const ButtonOptions& options)
    {
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const Opt<::Input::KeyChord> shortcut = ResolveShortcut(options);
        const Chrome::Paint paint = ResolvePaint(options);

        Element& button = BeginButtonWithPaint(id, options, ElementTypeOf<ButtonResult>, paint);
        ButtonResult::Data& data = button.DataAs<ButtonResult>();
        data.Label = CopyFrameString(label);

        const Color partColor = options.Text.FontColor.Or(paint.Content);
        TextOptions textOpts = TextOptions::Of(options, options._Label);
        textOpts.Text.FontColor = options._Label.Text.FontColor.Or(partColor);
        textOpts.Text.FontSize = options._Label.Text.FontSize.Or(fontSize);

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
                                                      .FontColor(options._Leading._FontColor.Or(partColor))
                                                      .FontSize(options._Leading._FontSize.Or(fontSize)));
            }

            Text(S("__label"), label, TextOptions(textOpts).TextWrap(textOpts.Text.Wrapping.Or(TextWrap::NoWrap)));

            if (options._Trailing._AffixIcon)
            {
                Icon(S("__trailing"), options._Trailing._AffixIcon, IconOptions{}
                                                       .FontColor(options._Trailing._FontColor.Or(partColor))
                                                       .FontSize(options._Trailing._FontSize.Or(fontSize)));
            }

            if (shortcut)
            {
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

    u16 IconButtonExtent(Icons::Icon icon, const ButtonOptions& options)
    {
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        Padding padding = ResolveIconButtonPadding(icon, options);
        Renderer::InlineMetrics metrics = Renderer::MeasureIcon(icon, fontSize);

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
