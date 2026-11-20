#include "loopui/pch.h"
#include "loopui/ui/components/checkbox.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        void DrawCheckboxBox(Element* outer, Rect32 boxRect)
        {
            auto* data = &outer->DataAs<CheckboxResult>();

            Color targetBg = data->IsChecked ? data->CheckedColor : data->UncheckedColor;
            Color bgColor = Animate(&data->BackgroundColor, targetBg, Motion::State);

            u16 boxCR = SquareCornerRadius((f32)data->BoxSize);

            const Border bw = ControlBorder();
            Color borderColor = data->IsChecked ? data->CheckedColor : Chrome::EdgeColor(Chrome::Edge::Control);
            Renderer::DrawBorder(boxRect, bgColor, borderColor, bw.Left, bw.Top, bw.Right, bw.Bottom, boxCR, boxCR, boxCR, boxCR);

            // The row is the interaction target, so the box reacts wherever the pointer is on it.
            Chrome::DrawStateOverlays(outer, boxRect, boxCR);

            f32 checkTarget = data->IsChecked ? 1.0f : 0.0f;
            f32 checkOpacity = Animate(&data->CheckOpacity, checkTarget, Motion::State);

            if (checkOpacity > 0.01f)
            {
                // Contrast against the checked fill rather than the animating one. The mark exists to
                // say the box is checked, so its hue should not chase the fill across the contrast
                // threshold mid-transition — that flips it while the glyph is at full opacity.
                Color checkColor = Chrome::ContentOn(data->CheckedColor).ScaleAlpha(checkOpacity);
                Renderer::DrawIcon(IconId::Checkmark, boxRect, checkColor, data->IconSize);
            }
        }

        void RenderCheckboxBox(Element* box)
        {
            if (Element* outer = VisualParentOf(box)) DrawCheckboxBox(outer, box->Geometry.BorderRect);
        }

        // The row's padding reserves the box's slot beside the label, so it draws the box itself
        // where a box child would have been placed, centred on the cross axis.
        void RenderCheckboxRow(Element* row)
        {
            // The component draws over its own surface, as any element's content does.
            DefaultRenderBackground(row);
            const auto& data = row->DataAs<CheckboxResult>();
            const Rect32 content = row->Geometry.ContentRect;
            const Element* label = FirstChildOf(row);
            const i32 box = data.BoxSize;
            const i32 left = label && data.LabelSide == CheckboxLabelSide::Left ? label->Geometry.BorderRect.Right + row->Layout.Gap : content.Left - box - (label ? row->Layout.Gap : 0);
            const i32 top = content.Top + max(0, content.Bottom - content.Top - box) / 2;
            DrawCheckboxBox(row, { left, top, left + box, top + box });
        }

        Size32 MeasureCheckboxRow(LayoutNode* node, Constraints)
        {
            const auto& data = AsElement(node)->DataAs<CheckboxResult>();
            // A row's baseline is its first child's. That was the box unless a label sat to its left,
            // and the box, a leaf, has its baseline at its bottom edge.
            if (!node->Hierarchy.First || data.LabelSide != CheckboxLabelSide::Left) SetContentBaseline(node, data.BoxSize, data.BoxSize, BaselineAnchor::Center);
            return { 0, data.BoxSize };
        }

        CheckboxResult CheckboxImpl(const SChar* id, bool isChecked, SString* label, const CheckboxOptions& options)
        {
            Color checkedColor = options._CheckedColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
            Color uncheckedColor = options._UncheckedColor.Or(Theme::GetColor(Theme::ColorToken::SurfaceMuted));

            ComponentSize size = EffectiveComponentSize(options._Size);
            u16 fontSize = options._Label.Text.FontSize.Or(options.Text.FontSize).Or((u16)Theme::FontSize());
            CheckboxMetrics metrics = GetCheckboxMetrics(size, fontSize);

            // The floor makes a checkbox the same height as every other control, so one sitting in a
            // settings row lines up with the buttons and fields beside it. The box keeps its own
            // ladder against the font — only the row around it grows. It draws no frame of its own
            // but still floors to the full one: what has to match is the slot a control occupies,
            // not the ink.
            ElementOptions checkboxDefaults = ElementOptions{}.Width(SizeFit()).Height(SizeFit()).KeyboardFocusable();
            if (!options.Layout.Height.Set) checkboxDefaults.Layout.MinHeight = ControlMinHeight(size);

            ElementOptions outerOpts = MergeElementOptions(static_cast<const ElementOptions&>(options), checkboxDefaults);
            outerOpts.Layout.Direction = FlexDirection::Row;
            outerOpts.Layout.AlignItems = AlignItems::Center;
            outerOpts.Layout.ColumnGap = ComponentGap(size);
            outerOpts.Behavior.MouseClickable = outerOpts.Behavior.MouseClickable.Or(true);
            outerOpts.Behavior.Hoverable = outerOpts.Behavior.Hoverable.Or(true);
            outerOpts.Behavior.SuppressHoverOverlay = true;
            outerOpts.Behavior.SuppressPressedOverlay = true;
            outerOpts.Style.Cursor = Cursor::Hand;

            // Folding the box into the row saves an element per checkbox, but only a start-packed,
            // single-line, unscrolled row puts it where a box child would have gone.
            const ElementLayout& layout = outerOpts.Layout;
            const Overflow overflow = layout.Overflow.Or(Overflow::Visible);
            const bool folded = layout.JustifyContent.Or(JustifyContent::Start) == JustifyContent::Start && layout.AlignContent.Or(AlignContent::Stretch) == AlignContent::Stretch &&
                                !layout.Wrap.Or(0) && !layout.Reverse.Or(0) && (overflow == Overflow::Visible || overflow == Overflow::Hidden) && !outerOpts.Style.MeasureContent;
            const bool hasLabel = label && label->Data && label->Data->Length > 0;
            const bool labelLeft = hasLabel && options._LabelSide == CheckboxLabelSide::Left;
            if (folded)
            {
                // BeginContainer applies the size's insets only to a row that set no padding, and this one now always does.
                Padding padding = layout.Padding.Or(outerOpts._Size ? GetComponentMetrics(*outerOpts._Size).Insets : Padding(0));
                (labelLeft ? padding.Right : padding.Left) += metrics.Box + (hasLabel ? *layout.ColumnGap : 0);
                outerOpts.Layout.Padding = padding;
                outerOpts.Style.RenderBackground = RenderCheckboxRow;
                outerOpts.Style.MeasureContent = MeasureCheckboxRow;
            }

            Element& outer = BeginContainer<CheckboxResult>(id, outerOpts);
            auto& data = outer.DataAs<CheckboxResult>();
            data.CheckedColor = checkedColor;
            data.UncheckedColor = uncheckedColor;
            data.BoxSize = metrics.Box;
            data.IconSize = metrics.Glyph;
            data.IsChecked = isChecked;
            data.Label = label ? CopyFrameString(*label) : SString{};
            data.LabelSide = options._LabelSide;

            Color fontColor = options._Label.Text.FontColor.Or(options.Text.FontColor).Or(Theme::GetColor(Theme::ColorToken::Text));
            if (labelLeft) Text(S("__label"), *label, TextOptions::Of(options, options._Label).FontColor(fontColor).FontSize(fontSize));

            if (!folded)
            {
                ElementOptions boxOpts = {};
                boxOpts.Layout.Width = SizePixels(metrics.Box);
                boxOpts.Layout.Height = SizePixels(metrics.Box);
                boxOpts.Layout.Border = ControlBorder();
                boxOpts.Style.RenderBackground = RenderCheckboxBox;
                boxOpts.Style.RenderForeground = [](Element*) {};
                MakeElement(S("__checkbox_box"), boxOpts);
            }

            if (hasLabel && !labelLeft) Text(S("__label"), *label, TextOptions::Of(options, options._Label).FontColor(fontColor).FontSize(fontSize));

            ElementResult baseResult = EndContainer();

            CheckboxResult result = MakeResult<CheckboxResult>(baseResult);
            result.Toggled = baseResult.Activated();
            return result;
        }
    } // namespace

    Json::Value CheckboxResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 7);
        Json::ObjectSet(arena, &value, S("checked"), Json::MakeBool(data.IsChecked));
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("labelSide"), Json::MakeString(arena, data.LabelSide == CheckboxLabelSide::Left ? S("left") : S("right")));
        Json::ObjectSet(arena, &value, S("boxSize"), Json::MakeNumber(data.BoxSize));
        Json::ObjectSet(arena, &value, S("iconSize"), Json::MakeNumber(data.IconSize));
        Json::ObjectSet(arena, &value, S("checkedColor"), CaptureColor(arena, data.CheckedColor));
        Json::ObjectSet(arena, &value, S("uncheckedColor"), CaptureColor(arena, data.UncheckedColor));
        return value;
    }

    CheckboxResult Checkbox(const SChar* id, bool isChecked, const CheckboxOptions& options)
    {
        return CheckboxImpl(id, isChecked, nullptr, options);
    }

    CheckboxResult Checkbox(const SChar* id, bool isChecked, SString label, const CheckboxOptions& options)
    {
        return CheckboxImpl(id, isChecked, &label, options);
    }
}
