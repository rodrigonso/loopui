#include "loopui/pch.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::Checkbox
{
    namespace
    {
        void DrawCheckboxBox(Element* outer, Rect32 boxRect)
        {
            auto* data = &outer->DataAs<Result>();
            const bool active = data->State != Checkbox::CheckState::Unchecked;
            const Border border = ControlBorder();
            const u16 radius = SquareCornerRadius((f32)data->BoxSize);
            const Color bgColor = Animation::To(&data->BackgroundColor, active ? data->CheckedColor : data->UncheckedColor, Motion::State);
            const Color borderColor = active ? data->CheckedColor : Chrome::EdgeColor(Chrome::Edge::Indicator);
            Renderer::DrawBorder(boxRect, bgColor, borderColor, border.Left, border.Top, border.Right, border.Bottom, radius, radius, radius, radius);
            Chrome::DrawStateOverlays(outer, boxRect, radius, bgColor);

            const f32 checkOpacity = Animation::To(&data->CheckOpacity, active ? 1.0f : 0.0f, Motion::State);
            if (checkOpacity > 0.01f)
            {
                const Icons::Icon glyph = data->State == Checkbox::CheckState::Indeterminate ? Icons::Id::Remove : Icons::Id::Checkmark;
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
            const auto& data = row->DataAs<Result>();
            const Rect32 content = row->Geometry.ContentRect;
            const Element* label = FirstChildOf(row);
            const i32 box = data.BoxSize;
            const i32 left = label && data.LabelSide == Checkbox::LabelSide::Left ? label->Geometry.BorderRect.Right + row->Layout.Gap : content.Left - box - (label ? row->Layout.Gap : 0);
            const i32 top = content.Top + max(0, content.Bottom - content.Top - box) / 2;
            DrawCheckboxBox(row, { left, top, left + box, top + box });
        }

        Size32 MeasureCheckboxRow(LayoutNode* node, Constraints)
        {
            const auto& data = AsElement(node)->DataAs<Result>();
            if (!node->Hierarchy.First || data.LabelSide != Checkbox::LabelSide::Left) SetContentBaseline(node, data.BoxSize, data.BoxSize, BaselineAnchor::Center);
            return { 0, data.BoxSize };
        }

        void Box(u16 size)
        {
            ElementOptions boxOpts = {};
            boxOpts.Layout.Width = SizePixels(size);
            boxOpts.Layout.Height = SizePixels(size);
            boxOpts.Layout.Border = ControlBorder();
            boxOpts.Style.RenderBackground = RenderCheckboxBox;
            boxOpts.Style.RenderForeground = [](Element*) {};
            MakeElement(S("__checkbox_box"), boxOpts);
        }

        Element& BeginRow(const SChar* id, CheckState state, const Options& options, bool hasLabel, bool custom)
        {
            const bool framed = options._Framed != 0;
            Color checkedColor = options._CheckedColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
            Color uncheckedColor = options._UncheckedColor.Or(framed ? Color{} : Chrome::FieldSurface());

            ComponentSize size = EffectiveComponentSize(options._Size);
            const u16 fontSize = options._Label.Text.FontSize.Or(options.Text.FontSize).Or((u16)Theme::FontSize());
            const CheckboxMetrics metrics = GetCheckboxMetrics(size, fontSize);

            const bool labelLeft = hasLabel && options._LabelSide == Checkbox::LabelSide::Left;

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
            const bool folded = !custom && layout.JustifyContent.Or(JustifyContent::Start) == JustifyContent::Start && layout.AlignContent.Or(AlignContent::Stretch) == AlignContent::Stretch &&
                                !layout.Wrap.Or(0) && !layout.Reverse.Or(0) && (overflow == Overflow::Visible || overflow == Overflow::Hidden) && !outerOpts.Style.MeasureContent;
            if (folded)
            {
                Padding padding = layout.Padding.Or(outerOpts._Size ? GetComponentMetrics(*outerOpts._Size).Insets : Padding(0));
                (labelLeft ? padding.Right : padding.Left) += metrics.Box + (hasLabel ? *layout.ColumnGap : 0);
                outerOpts.Layout.Padding = padding;
                outerOpts.Style.RenderBackground = RenderCheckboxRow;
                outerOpts.Style.MeasureContent = MeasureCheckboxRow;
            }

            Element& outer = BeginContainer<Result>(id, outerOpts);
            if (folded) outer.ContentMinHeightIsNatural = 1;
            auto& data = outer.DataAs<Result>();
            data.CheckedColor = checkedColor;
            data.UncheckedColor = uncheckedColor;
            data.BoxSize = metrics.Box;
            data.IconSize = metrics.Glyph;
            data.State = state;
            data.Label = {};
            data.LabelSide = options._LabelSide;
            data.TrailingBox = !folded && labelLeft;

            if (!folded && !labelLeft) Box(metrics.Box);
            return outer;
        }
    }

    Element& Begin(const SChar* id, CheckState state, const Options& options)
    {
        return BeginRow(id, state, options, true, true);
    }

    Element& Begin(const SChar* id, bool isChecked, const Options& options)
    {
        return Begin(id, isChecked ? CheckState::Checked : CheckState::Unchecked, options);
    }

    Result End()
    {
        Element* row = GetCurrentParent();
        const auto& data = row->DataAs<Result>();
        if (data.TrailingBox) Box(data.BoxSize);
        Result result = MakeResult<Result>(EndContainer());
        result.Toggled = result.Activated();
        return result;
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        constexpr const SChar* states[] = { S("unchecked"), S("checked"), S("indeterminate") };
        Json::ObjectSet(arena, &value, S("checked"), Json::MakeBool(data.State == Checkbox::CheckState::Checked));
        Json::ObjectSet(arena, &value, S("indeterminate"), Json::MakeBool(data.State == Checkbox::CheckState::Indeterminate));
        Json::ObjectSet(arena, &value, S("checkState"), Json::MakeString(arena, states[(u8)data.State]));
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("labelSide"), Json::MakeString(arena, data.LabelSide == Checkbox::LabelSide::Left ? S("left") : S("right")));
        Json::ObjectSet(arena, &value, S("boxSize"), Json::MakeNumber(data.BoxSize));
        Json::ObjectSet(arena, &value, S("iconSize"), Json::MakeNumber(data.IconSize));
        Json::ObjectSet(arena, &value, S("checkedColor"), CaptureColor(arena, data.CheckedColor));
        Json::ObjectSet(arena, &value, S("uncheckedColor"), CaptureColor(arena, data.UncheckedColor));
        return value;
    }

    Result Build(const SChar* id, bool isChecked, const Options& options)
    {
        return Build(id, isChecked ? Checkbox::CheckState::Checked : Checkbox::CheckState::Unchecked, SString{}, options);
    }

    Result Build(const SChar* id, bool isChecked, SString label, const Options& options)
    {
        return Build(id, isChecked ? Checkbox::CheckState::Checked : Checkbox::CheckState::Unchecked, label, options);
    }

    Result Build(const SChar* id, Checkbox::CheckState state, const Options& options)
    {
        return Build(id, state, SString{}, options);
    }

    Result Build(const SChar* id, Checkbox::CheckState state, SString label, const Options& options)
    {
        const bool hasLabel = !SString_IsEmpty(label);
        Element& outer = BeginRow(id, state, options, hasLabel, false);
        if (hasLabel)
        {
            outer.DataAs<Result>().Label = CopyFrameString(label);
            TextOptions part = options._Label;
            const u16 fontSize = part.Text.FontSize.Or(options.Text.FontSize).Or((u16)Theme::FontSize());
            part.Text = ResolveLabelText(options.Text, part, Theme::GetColor(Theme::ColorToken::Text), fontSize);
            Text(S("__label"), label, part);
        }
        return End();
    }
}
