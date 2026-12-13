#include "loopui/pch.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/spinner.h"
#include "loopui/ui/components/internal/component.h"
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
            if (options._Toggled && options._Variant != ButtonVariant::Primary && options._Variant != ButtonVariant::Danger)
            {
                paint.Fill = Theme::GetColor(Theme::ColorToken::Selection);
                paint.Content = Theme::GetColor(Theme::ColorToken::Text);
                paint.Outline = Theme::GetColor(Theme::ColorToken::Accent);
            }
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

        bool CanInlineLabel(const TextOptions& o)
        {
            // The inline path has no child to own interaction, layout or renderer overrides.
            if (o._Selectable || o._Size) return false;
            const ElementLayout& l = o.Layout;
            const ElementStyleOptions& s = o.Style;
            const ElementBehaviorOptions& b = o.Behavior;
            const bool layout = l.Margin || l.Padding || l.Border || l.Width || l.Height || l.MaxWidth || l.MaxHeight || l.MinWidth || l.MinHeight ||
                                l.RowGap || l.ColumnGap || l.Inset || l.FlexGrow || l.FlexShrink || l.Direction || l.JustifyContent || l.AlignItems ||
                                l.AlignSelf || l.AlignContent || l.Overflow || l.Position || l.Wrap || l.Reverse;
            const bool style = s.RenderBackground || s.RenderForeground || s.Cursor || s.Layer || s.MeasureContent || s.BackgroundColor || s.BorderColor ||
                               s.BorderRadius || s.Opacity || s.PixelSnapping || s.Material || s.Shadow;
            const bool behavior = b.Hoverable || b.Draggable || b.HideScrollbar || b.MouseClickable || b.DropKinds || b.KeyboardFocusable ||
                                  b.KeyboardActivatable || b.ArrowNav || b.FocusScope || b.Disabled ||
                                  b.Selected || b.SuppressHoverOverlay || b.SuppressPressedOverlay || b.SuppressKeyboardFocusRing || b.SkipTabOrder || b.CaptureTab ||
                                  b.TouchAction;
            return !layout && !style && !behavior;
        }

        Size32 MeasureLabelButton(LayoutNode* node, Constraints constraints)
        {
            constraints.MaxWidth = SizeUnbounded;
            return Internal::MeasureLabel(node, &AsElement(node)->DataAs<ButtonResult>().LabelText, constraints);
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
            Internal::DrawLabel(&label, { x, y, x + w, y + h });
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
                                          .BackgroundColor(paint.Fill)
                                          .BorderColor(paint.Outline)
                                          .Row()
                                          .JustifyContent(JustifyContent::Center)
                                          .AlignItems(AlignItems::Center)
                                          .BorderRadius(BorderRadius(ControlCornerRadius(size)))
                                          .KeyboardFocusable();

            if (options._Variant == ButtonVariant::Secondary || options._Variant == ButtonVariant::Primary || options._Variant == ButtonVariant::Danger)
            {
                defaults.BoxShadow(Theme::Shadow(Theme::Elevation::Control));
            }

            if (!options._Square && !options.Layout.Height.Set)
            {
                defaults.Layout.MinHeight = ControlMinHeight(size, options.Layout.Border.Or(ControlBorder()));
            }

            ElementOptions co = MergeElementOptions(options, defaults);

            co.Behavior.MouseClickable = co.Behavior.MouseClickable.Or(true);
            co.Behavior.Hoverable = co.Behavior.Hoverable.Or(true);
            if (options._Loading) co.Behavior.Disabled = true;
            if (options._Toggled) co.Behavior.Selected = co.Behavior.Selected.Or(true);
            co.Style.Cursor = options.Style.Cursor.Or(co.Behavior.MouseClickable.Or(false) ? Cursor::Hand : Cursor::Arrow);

            Element& element = BeginContainer(id, co, type);
            if (element.Is<ButtonResult>())
            {
                ButtonResult::Data& data = element.DataAs<ButtonResult>();
                data.Label = {};
                data.Icon = {};
                data.Variant = options._Variant;
                data.Loading = options._Loading;
                data.Toggled = options._Toggled;
            }
            if (element.Is<IconButtonResult>()) element.DataAs<IconButtonResult>() = { .Variant = options._Variant, .Loading = options._Loading, .Toggled = options._Toggled };
            return element;
        }
    }

    Json::Value ButtonResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        constexpr const SChar* variants[] = { S("none"), S("secondary"), S("primary"), S("ghost"), S("danger"), S("outline") };
        Json::ObjectSet(arena, &value, S("variant"), Json::MakeString(arena, variants[(u8)data.Variant]));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        Json::ObjectSet(arena, &value, S("truncated"), Json::MakeBool(data.LabelText.Truncated));
        Json::ObjectSet(arena, &value, S("loading"), Json::MakeBool(data.Loading));
        Json::ObjectSet(arena, &value, S("toggled"), Json::MakeBool(data.Toggled));
        return value;
    }

    Element& BeginButton(const SChar* id, const ButtonOptions& options, const ElementType& type)
    {
        Element& element = BeginButtonWithPaint(id, options, type, ResolvePaint(options));
        if (element.Is<ButtonResult>()) element.DataAs<ButtonResult>().LabelText = {};
        return element;
    }

    ElementResult EndButton() { return EndContainer(); }

    ButtonResult Button(const SChar* id, SString label)
    {
        static const ButtonOptions s_defaultOptions = {};
        return Button(id, label, s_defaultOptions);
    }

    ButtonResult Button(const SChar* id, SString label, const ButtonOptions& options)
    {
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const Opt<::Input::KeyChord> shortcut = ResolveShortcut(options);
        const Chrome::Paint paint = ResolvePaint(options);

        Element& button = BeginButtonWithPaint(id, options, ElementTypeOf<ButtonResult>, paint);
        ButtonResult::Data& data = button.DataAs<ButtonResult>();
        data.Label = CopyFrameString(label);

        const Color partColor = options.Text.FontColor.Or(paint.Content);
        const ElementText labelText = ResolveLabelText(options.Text, options._Label, partColor, fontSize);

        const LayoutSpec& layout = button.Layout;
        const bool loneLabel = !options._Loading && !options._Leading._AffixIcon && !options._Trailing._AffixIcon && !shortcut && CanInlineLabel(options._Label) &&
                               labelText.Overflow.Or(Renderer::TextOverflow::Hidden) == Renderer::TextOverflow::Hidden;
        const bool simpleLayout = layout.Direction == FlexDirection::Row && !layout.Reverse && layout.JustifyContent <= JustifyContent::Center && layout.AlignItems <= AlignItems::Center &&
                                  layout.AlignContent == AlignContent::Stretch && (layout.Overflow == Overflow::Visible || layout.Overflow == Overflow::Hidden);
        if (loneLabel && simpleLayout && !options.Style.RenderBackground && !options.Style.MeasureContent && Internal::PrepareLabel(&data.LabelText, data.Label, labelText))
        {
            button.Style.RenderBackground = RenderLabelButton;
            button.Measure = MeasureLabelButton;
            button.ContentMinHeightIsNatural = 1;
        }
        else
        {
            data.LabelText = {};
            if (options._Loading)
            {
                Spinner(S("__spinner"), SpinnerOptions{}.Diameter(fontSize).Color(partColor));
            }
            else if (options._Leading._AffixIcon)
            {
                Icon(S("__leading"), options._Leading._AffixIcon, IconOptions{}
                                                      .FontColor(options._Leading._FontColor.Or(partColor))
                                                      .FontSize(options._Leading._FontSize.Or(fontSize)));
            }

            TextOptions textOpts(options._Label);
            textOpts.Text = labelText;
            Text(S("__label"), label, textOpts);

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

    Padding ResolveIconButtonPadding(Icons::Icon icon, const ButtonOptions& options)
    {
        u16 inset = 0;
        if (options.Layout.Padding)
        {
            const Padding p = *options.Layout.Padding;
            const bool uniform = p.Top == p.Bottom && p.Left == p.Right && p.Top == p.Left;
            if (!uniform || options.Layout.Width || options.Layout.Height) return p;
            inset = p.Top;
        }
        else inset = ComponentPadding(EffectiveComponentSize(options._Size)).Top;

        const auto metrics = Renderer::MeasureIcon(icon, options.Text.FontSize.Or((u16)Theme::FontSize()));
        return SquareIconPadding(metrics.Natural.Width, metrics.LineBox.Height, inset);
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
            if (options._Loading)
            {
                Spinner(S("__spinner"), SpinnerOptions{}.Diameter(fontSize).Color(iconColor));
            }
            else
            {
                Icon(S("__icon"), icon, IconOptions{}.FontColor(iconColor).FontSize(fontSize));
            }
        }
        return MakeResult<IconButtonResult>(EndButton());
    }
}
