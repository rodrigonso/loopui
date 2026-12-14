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

namespace UI::Button
{
    namespace
    {
        Chrome::Emphasis EmphasisOf(Button::Variant variant)
        {
            switch (variant)
            {
            case Button::Variant::Primary: return Chrome::Emphasis::Accent;
            case Button::Variant::Danger: return Chrome::Emphasis::Danger;
            case Button::Variant::Outline: return Chrome::Emphasis::Outline;
            case Button::Variant::Ghost: return Chrome::Emphasis::Quiet;
            default: return Chrome::Emphasis::Neutral;
            }
        }

        Chrome::Paint ResolvePaint(const Options& options)
        {
            Chrome::Paint paint = Chrome::FillFor(EmphasisOf(options._Variant));
            if (options._Variant == Button::Variant::None) paint.Fill = {};
            if (options._Toggled && options._Variant != Button::Variant::Primary && options._Variant != Button::Variant::Danger)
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

        Opt<::Input::KeyChord> ResolveShortcut(const Options& options)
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
            return Internal::MeasureLabel(node, &AsElement(node)->DataAs<Result>().LabelText, constraints);
        }

        template <typename TAlign> i32 AlignedOffset(i32 free, TAlign align) { return align == TAlign::End ? free : align == TAlign::Center ? free / 2 : 0; }

        void RenderLabelButton(Element* button)
        {
            DefaultRenderBackground(button);
            TextResult::Data& label = button->DataAs<Result>().LabelText;
            const Rect32 content = button->Geometry.ContentRect;
            const i32 cw = max(0, content.Right - content.Left), ch = max(0, content.Bottom - content.Top);
            const i32 w = label.Metrics.LineBox.Width, h = min((i32)label.Metrics.LineBox.Height, ch);
            const i32 x = content.Left + AlignedOffset(max(0, cw - w), button->Layout.JustifyContent);
            const i32 y = content.Top + AlignedOffset(ch - h, button->Layout.AlignItems);
            Internal::DrawLabel(&label, { x, y, x + w, y + h });
            label.Truncated = w > cw;
        }
        Element& BeginButtonWithPaint(const SChar* id, const Options& options, const ElementType& type, const Chrome::Paint& paint)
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

            if (options._Variant == Button::Variant::Secondary || options._Variant == Button::Variant::Primary || options._Variant == Button::Variant::Danger)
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
            if (element.Is<Result>())
            {
                Result::Data& data = element.DataAs<Result>();
                data.Label = {};
                data.Icon = {};
                data.Variant = options._Variant;
                data.Loading = options._Loading;
                data.Toggled = options._Toggled;
            }
            if (element.Is<IconResult>()) element.DataAs<IconResult>() = { .Variant = options._Variant, .Loading = options._Loading, .Toggled = options._Toggled };
            return element;
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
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

    Element& Begin(const SChar* id, const Options& options, const ElementType& type)
    {
        Element& element = BeginButtonWithPaint(id, options, type, ResolvePaint(options));
        if (element.Is<Result>()) element.DataAs<Result>().LabelText = {};
        return element;
    }

    ElementResult End() { return EndContainer(); }

    Result Build(const SChar* id, SString label)
    {
        static const Options s_defaultOptions = {};
        return Build(id, label, s_defaultOptions);
    }

    Result Build(const SChar* id, SString label, const Options& options)
    {
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const Opt<::Input::KeyChord> shortcut = ResolveShortcut(options);
        const Chrome::Paint paint = ResolvePaint(options);

        Element& button = BeginButtonWithPaint(id, options, ElementTypeOf<Result>, paint);
        Result::Data& data = button.DataAs<Result>();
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
                Badge::BuildHotKey(S("__shortcut"), *shortcut, Badge::Options{}.Margin(Margin(0, 0, 0, MarginAuto)).Small());
            }
        }
        return MakeResult<Result>(End());
    }

    Padding ResolveIconPadding(Icons::Icon icon, const Options& options)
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

    u16 IconExtent(Icons::Icon icon, const Options& options)
    {
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        Padding padding = ResolveIconPadding(icon, options);
        Renderer::InlineMetrics metrics = Renderer::MeasureIcon(icon, fontSize);

        u16 width = (u16)(metrics.Natural.Width + padding.Left + padding.Right + c_controlBorderFrame);
        u16 height = (u16)(metrics.LineBox.Height + padding.Top + padding.Bottom + c_controlBorderFrame);
        return max(width, height);
    }

    IconResult BuildIcon(const SChar* id, Icons::Icon icon, const Options& options)
    {
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        Options ico = options;
        ico.Layout.Padding = ResolveIconPadding(icon, options);
        ico._Square = true;

        Element& button = Begin<IconResult>(id, ico);
        button.DataAs<IconResult>().Icon = icon;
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
        return MakeResult<IconResult>(End());
    }
}
