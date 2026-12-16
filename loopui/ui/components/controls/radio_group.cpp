#include "loopui/pch.h"
#include "loopui/ui/components/controls/radio_group.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/item_scope.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::RadioGroup
{
    namespace
    {
        bool IsSelectable(const Item* items, u32 count, i32 index) { return index >= 0 && index < (i32)count && !items[index].Disabled; }

        i32 StepCursor(const Item* items, u32 count, i32 from, i32 step)
        {
            for (u32 n = 1; n <= count; ++n)
            {
                const i32 index = (((from + step * (i32)n) % (i32)count) + (i32)count) % (i32)count;
                if (IsSelectable(items, count, index)) return index;
            }
            return from;
        }

        i32 EdgeCursor(const Item* items, u32 count, bool last)
        {
            for (u32 n = 0; n < count; ++n)
            {
                const i32 index = last ? (i32)(count - 1 - n) : (i32)n;
                if (IsSelectable(items, count, index)) return index;
            }
            return -1;
        }

        i32 NavigatedCursor(const Item* items, u32 count, i32 cursor, const Input::NavigateInfo& nav)
        {
            if (!nav.Valid) return cursor;
            const i32 delta = nav.DeltaX != 0 ? nav.DeltaX : nav.DeltaY;
            if (delta == 0) return cursor;
            switch (nav.DeltaUnit)
            {
            case Input::Unit::Line:
            case Input::Unit::Document:
            case Input::Unit::Page: return EdgeCursor(items, count, delta > 0);
            default: return cursor < 0 ? EdgeCursor(items, count, delta < 0) : StepCursor(items, count, cursor, delta > 0 ? 1 : -1);
            }
        }

        f32 DotDiameter(u16 circle)
        {
            i32 dot = max(4, (i32)(circle * 3 + 4) / 8);
            if ((dot & 1) != (circle & 1)) dot += 1;
            return (f32)dot;
        }

        void RenderRadioItem(Element* item)
        {
            auto& data = item->DataAs<ItemResult>();
            const Rect32 content = item->Geometry.ContentRect;
            const i32 circle = data.CircleSize;
            const i32 left = content.Left - item->Layout.Gap - circle;
            const i32 top = !SString_IsEmpty(data.Description) ? content.Top : (content.Top + max(0, content.Bottom - content.Top - circle) / 2);
            const Rect32 box = { left, top, left + circle, top + circle };
            const u16 radius = (u16)(circle / 2);

            const Color fill = Animation::To(&data.Fill, data.Selected ? data.SelectedColor : Chrome::FieldSurface(), Motion::State);
            const Color edge = data.Selected ? data.SelectedColor : Chrome::EdgeColor(Chrome::Edge::Indicator);
            const Border bw = ControlBorder();
            Renderer::DrawBorder(box, fill, edge, bw.Left, bw.Top, bw.Right, bw.Bottom, radius, radius, radius, radius);

            Chrome::DrawStateOverlays(item, box, radius, fill);

            const f32 dotT = Animation::To(&data.Dot, data.Selected ? 1.0f : 0.0f, Motion::State);
            if (dotT > 0.01f)
            {
                const f32 dot = DotDiameter(data.CircleSize) * (0.5f + 0.5f * dotT);
                const Color dotColor = Chrome::ContentOn(data.SelectedColor).ScaleAlpha(dotT);
                Renderer::FillEllipse((f32)(box.Left + box.Right) * 0.5f, (f32)(box.Top + box.Bottom) * 0.5f, dot * 0.5f, dot * 0.5f, dotColor);
            }

            const Element* group = data.Cursor ? GetElement(data.Group) : nullptr;
            if (group) UI::DrawFocusRing(item->Geometry.BorderRect, item->Style.BorderRadius, group->State.SampleFocusT());
        }

        Size32 MeasureRadioItem(LayoutNode* node, Constraints)
        {
            const auto& data = AsElement(node)->DataAs<ItemResult>();
            return { 0, data.CircleSize };
        }

        ElementOptions ItemOptions(ComponentSize size, u16 circle, u16 gap, bool disabled, bool groupDisabled, bool hasDescription)
        {
            const u16 padY = hasDescription ? Sp(Theme::Spacing::XS) : 0;
            ElementOptions item = ElementOptions{}
                                      .Row()
                                      .AlignItems(hasDescription ? AlignItems::Start : AlignItems::Center)
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .MinHeight(ControlMinHeight(size))
                                      .Gap(gap)
                                      .Padding(Padding(padY, 0, padY, (u16)(circle + gap)))
                                      .Clickable()
                                      .Hoverable()
                                      .SuppressHoverOverlay()
                                      .SuppressPressedOverlay()
                                      .Disabled(disabled)
                                      .SetCursor(Cursor::Hand);
            item.Style.RenderBackground = RenderRadioItem;
            item.Style.MeasureContent = MeasureRadioItem;
            if (groupDisabled) item.Style.Opacity = 1.0f;
            return item;
        }
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("description"), CaptureString(arena, data.Description));
        return value;
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeNumber(data.Selected));
        Json::ObjectSet(arena, &value, S("value"), CaptureString(arena, data.Value));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        return value;
    }

    struct BuildFrame : Internal::ItemScope<Item>
    {
        Color SelectedColor = {};
        u16 Circle = 0;
        u16 FontSize = 0;
        i32 Selected = -1;
        i32 Value = -1;
        i32 Cursor = -1;
    };

    Element& Begin(const SChar* id, const Item* items, u32 count, i32 selected, const Options& options)
    {
        S_FAIL_IF(count && !items);
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const CheckboxMetrics metrics = GetCheckboxMetrics(size, fontSize);
        const Color selectedColor = options._SelectedColor.Or(Theme::GetColor(Theme::ColorToken::Accent));

        const bool horizontal = options.Layout.Direction.Or(FlexDirection::Column) == FlexDirection::Row;
        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Column()
                                      .AlignItems(horizontal ? AlignItems::Center : AlignItems::Start)
                                      .Gap(horizontal ? Sp(Theme::Spacing::L) : 0);
        ElementOptions rootOpts = MergeElementOptions(options, defaults);
        rootOpts.Behavior.KeyboardActivatable = options.Behavior.KeyboardActivatable.Or(options.Behavior.KeyboardFocusable.Or(true));
        rootOpts.Behavior.SuppressKeyboardFocusRing = true;

        Element& root = BeginContainer<Result>(id, rootOpts);
        auto& data = root.DataAs<Result>();
        const bool focused = root.State.KeyboardFocus != KeyboardFocusState::None;

        i32 next = selected >= 0 && selected < (i32)count ? selected : -1;
        i32 cursor = next;
        if (!IsSelectable(items, count, cursor)) cursor = focused && IsSelectable(items, count, data.Cursor) ? data.Cursor : EdgeCursor(items, count, false);

        auto& f = Internal::BeginItems<Result, BuildFrame>(root, items, count, options.Text, size);
        f.SelectedColor = selectedColor;
        f.Circle = metrics.Box;
        f.FontSize = fontSize;
        f.Selected = selected;
        f.Value = next;
        f.Cursor = cursor;
        return root;
    }

    Element& BeginItem(u32 index)
    {
        auto& f = Internal::Items<Result>();
        const Item& model = f.At(index);
        const Element& root = *GetCurrentParent();
        const bool disabled = root.Behavior.Disabled || model.Disabled;
        Element& item = BeginContainer<ItemResult>(KeyedID(S("__item"), index),
            ItemOptions(f.Size, f.Circle, ComponentGap(f.Size), disabled, root.Behavior.Disabled, !SString_IsEmpty(model.Description)));
        item.ContentMinHeightIsNatural = 1;
        auto& data = item.DataAs<ItemResult>();
        data.Label = CopyFrameString(model.Label);
        data.Description = CopyFrameString(model.Description);
        data.SelectedColor = f.SelectedColor;
        data.Group = root.ID;
        data.CircleSize = f.Circle;
        data.Selected = item.Behavior.Selected = (i32)index == f.Selected;
        data.Cursor = (i32)index == f.Cursor;
        return item;
    }

    ItemResult EndItem()
    {
        const auto item = MakeResult<ItemResult>(EndContainer());
        auto& f = Internal::Items<Result>();
        if (!item.Box->Behavior.Disabled && item.Activated()) f.Value = f.Cursor = (i32)f.Next;
        ++f.Next;
        return item;
    }

    ItemResult BuildItem(u32 index)
    {
        const auto& f = Internal::Items<Result>();
        const auto& data = BeginItem(index).DataAs<ItemResult>();
        const bool description = !SString_IsEmpty(data.Description);
        if (description) BeginContainer(S("__content"), ElementOptions{}.Column().Width(SizeFit()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XS)));
        if (!SString_IsEmpty(data.Label))
            Text(S("__label"), data.Label, f.LabelOptions().FontColor(f.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text))).FontSize(f.FontSize));
        if (description)
        {
            Text(S("__description"), data.Description, f.LabelOptions()
                .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                .FontSize((u16)max(10.0f, floorf((f32)f.FontSize * Theme::Type::Caption))));
            EndContainer();
        }
        return EndItem();
    }

    Result End()
    {
        const auto& f = Internal::FinishItems<Result>();
        const Item* items = f.Items;
        const u32 count = f.Count;
        i32 next = f.Value;
        i32 cursor = f.Cursor;
        const bool groupDisabled = GetCurrentParent()->Behavior.Disabled;
        auto& data = GetCurrentParent()->DataAs<Result>();
        Result result = MakeResult<Result>(EndContainer());
        if (!groupDisabled && result.IsKeyboardActive())
        {
            for (const KeyboardOp& op : result.Keyboard)
            {
                if (op.Kind == KeyboardOpKind::Navigate)
                {
                    const i32 moved = NavigatedCursor(items, count, cursor, op.Navigate);
                    if (moved != cursor && IsSelectable(items, count, moved))
                    {
                        cursor = moved;
                        next = moved;
                    }
                }
                else if ((op.Kind == KeyboardOpKind::Space || op.Kind == KeyboardOpKind::Submit) && IsSelectable(items, count, cursor))
                {
                    next = cursor;
                }
            }
        }

        i32 index = 0;
        for (Element* item = FirstChildOf(result.Box); item; item = NextSiblingOf(item))
        {
            if (!item->Is<ItemResult>()) continue;
            auto& itemData = item->DataAs<ItemResult>();
            itemData.Selected = item->Behavior.Selected = index == next;
            itemData.Cursor = index == cursor;
            ++index;
        }

        data.Selected = next;
        data.Cursor = cursor;
        data.Value = next >= 0 ? CopyFrameString(items[next].Label) : SString{};

        result.Selected = next;
        result.Changed = next != f.Selected;
        return result;
    }

    Result Build(const SChar* id, const Item* items, u32 count, i32 selected, const Options& options)
    {
        Begin(id, items, count, selected, options);
        for (u32 i = 0; i < count; ++i) BuildItem(i);
        return End();
    }
}
