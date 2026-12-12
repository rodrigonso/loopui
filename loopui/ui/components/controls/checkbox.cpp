#include "loopui/pch.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        void DrawCheckboxBox(Element* outer, Rect32 boxRect)
        {
            auto* data = &outer->DataAs<CheckboxResult>();
            const bool active = data->State != CheckState::Unchecked;
            const Border border = ControlBorder();
            const u16 radius = SquareCornerRadius((f32)data->BoxSize);
            const Color bgColor = Animate(&data->BackgroundColor, active ? data->CheckedColor : data->UncheckedColor, Motion::State);
            const Color borderColor = active ? data->CheckedColor : Chrome::EdgeColor(Chrome::Edge::Indicator);
            Renderer::DrawBorder(boxRect, bgColor, borderColor, border.Left, border.Top, border.Right, border.Bottom, radius, radius, radius, radius);
            Chrome::DrawStateOverlays(outer, boxRect, radius, bgColor);

            const f32 checkOpacity = Animate(&data->CheckOpacity, active ? 1.0f : 0.0f, Motion::State);
            if (checkOpacity > 0.01f)
            {
                const Icons::Icon glyph = data->State == CheckState::Indeterminate ? Icons::Id::Remove : Icons::Id::Checkmark;
                Renderer::DrawIcon(glyph, boxRect, Chrome::ContentOn(data->CheckedColor).ScaleAlpha(checkOpacity), data->IconSize);
            }
        }

        void RenderCheckboxBox(Element* box)
        {
            if (Element* outer = VisualParentOf(box)) DrawCheckboxBox(outer, box->Geometry.BorderRect);
        }

        void RenderCheckboxRow(Element* row)
        {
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
            if (!node->Hierarchy.First || data.LabelSide != CheckboxLabelSide::Left) SetContentBaseline(node, data.BoxSize, data.BoxSize, BaselineAnchor::Center);
            return { 0, data.BoxSize };
        }

        CheckboxResult CheckboxImpl(const SChar* id, CheckState state, SString* label, const CheckboxOptions& options)
        {
            const bool framed = options._Framed != 0;
            Color checkedColor = options._CheckedColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
            Color uncheckedColor = options._UncheckedColor.Or(framed ? Color{} : Chrome::FieldSurface());

            ComponentSize size = EffectiveComponentSize(options._Size);
            u16 fontSize = options._Label.Text.FontSize.Or(options.Text.FontSize).Or((u16)Theme::FontSize());
            CheckboxMetrics metrics = GetCheckboxMetrics(size, fontSize);

            const bool hasLabel = label && label->Data && label->Data->Length > 0;
            const bool labelLeft = hasLabel && options._LabelSide == CheckboxLabelSide::Left;

            ElementOptions checkboxDefaults = framed
                ? Chrome::FieldFrame(size, FieldStyle::Outlined).Width(SizeFit()).Height(SizeFit()).KeyboardFocusable()
                : ElementOptions{}.Width(SizeFit()).Height(SizeFit()).KeyboardFocusable();
            if (framed && !options.Layout.Padding && checkboxDefaults.Layout.Padding)
            {
                const u16 innerHeight = (u16)(ComputeControlHeightNoBorder(size) + 0.5f);
                const u16 boxInset = innerHeight > metrics.Box ? (u16)((innerHeight - metrics.Box) / 2) : (u16)0;
                if (!hasLabel)
                {
                    checkboxDefaults.Layout.Padding->Left = boxInset;
                    checkboxDefaults.Layout.Padding->Right = boxInset;
                }
                else if (labelLeft)
                {
                    checkboxDefaults.Layout.Padding->Right = boxInset;
                }
                else
                {
                    checkboxDefaults.Layout.Padding->Left = boxInset;
                }
            }
            if (!options.Layout.Height.Set) checkboxDefaults.Layout.MinHeight = ControlMinHeight(size);

            ElementOptions outerOpts = MergeElementOptions(options, checkboxDefaults);
            outerOpts.Layout.Direction = FlexDirection::Row;
            outerOpts.Layout.AlignItems = AlignItems::Center;
            outerOpts.Layout.ColumnGap = ComponentGap(size);
            outerOpts.Behavior.MouseClickable = outerOpts.Behavior.MouseClickable.Or(true);
            outerOpts.Behavior.Hoverable = outerOpts.Behavior.Hoverable.Or(true);
            if (!framed)
            {
                outerOpts.Behavior.SuppressHoverOverlay = true;
                outerOpts.Behavior.SuppressPressedOverlay = true;
            }
            outerOpts.Style.Cursor = Cursor::Hand;

            const ElementLayout& layout = outerOpts.Layout;
            const Overflow overflow = layout.Overflow.Or(Overflow::Visible);
            const bool folded = layout.JustifyContent.Or(JustifyContent::Start) == JustifyContent::Start && layout.AlignContent.Or(AlignContent::Stretch) == AlignContent::Stretch &&
                                !layout.Wrap.Or(0) && !layout.Reverse.Or(0) && (overflow == Overflow::Visible || overflow == Overflow::Hidden) && !outerOpts.Style.MeasureContent;
            if (folded)
            {
                Padding padding = layout.Padding.Or(outerOpts._Size ? GetComponentMetrics(*outerOpts._Size).Insets : Padding(0));
                (labelLeft ? padding.Right : padding.Left) += metrics.Box + (hasLabel ? *layout.ColumnGap : 0);
                outerOpts.Layout.Padding = padding;
                outerOpts.Style.RenderBackground = RenderCheckboxRow;
                outerOpts.Style.MeasureContent = MeasureCheckboxRow;
            }

            Element& outer = BeginContainer<CheckboxResult>(id, outerOpts);
            if (folded) outer.ContentMinHeightIsNatural = 1;
            auto& data = outer.DataAs<CheckboxResult>();
            data.CheckedColor = checkedColor;
            data.UncheckedColor = uncheckedColor;
            data.BoxSize = metrics.Box;
            data.IconSize = metrics.Glyph;
            data.State = state;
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
    }

    Json::Value CheckboxResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        constexpr const SChar* states[] = { S("unchecked"), S("checked"), S("indeterminate") };
        Json::ObjectSet(arena, &value, S("checked"), Json::MakeBool(data.State == CheckState::Checked));
        Json::ObjectSet(arena, &value, S("indeterminate"), Json::MakeBool(data.State == CheckState::Indeterminate));
        Json::ObjectSet(arena, &value, S("checkState"), Json::MakeString(arena, states[(u8)data.State]));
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
        return CheckboxImpl(id, isChecked ? CheckState::Checked : CheckState::Unchecked, nullptr, options);
    }

    CheckboxResult Checkbox(const SChar* id, bool isChecked, SString label, const CheckboxOptions& options)
    {
        return CheckboxImpl(id, isChecked ? CheckState::Checked : CheckState::Unchecked, &label, options);
    }

    CheckboxResult Checkbox(const SChar* id, CheckState state, const CheckboxOptions& options)
    {
        return CheckboxImpl(id, state, nullptr, options);
    }

    CheckboxResult Checkbox(const SChar* id, CheckState state, SString label, const CheckboxOptions& options)
    {
        return CheckboxImpl(id, state, &label, options);
    }
}
