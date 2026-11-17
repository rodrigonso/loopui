#include "loopui/pch.h"
#include "loopui/ui/components/radio_group.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/input/builtin_actions.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        bool IsSelectable(const RadioGroupItem* items, u32 count, i32 index) { return index >= 0 && index < (i32)count && !items[index].Disabled; }

        // The nearest enabled item from `from` in step's direction, wrapping round; `from` when none is.
        i32 StepCursor(const RadioGroupItem* items, u32 count, i32 from, i32 step)
        {
            for (u32 n = 1; n <= count; ++n)
            {
                const i32 index = (((from + step * (i32)n) % (i32)count) + (i32)count) % (i32)count;
                if (IsSelectable(items, count, index)) return index;
            }
            return from;
        }

        i32 EdgeCursor(const RadioGroupItem* items, u32 count, bool last)
        {
            for (u32 n = 0; n < count; ++n)
            {
                const i32 index = last ? (i32)(count - 1 - n) : (i32)n;
                if (IsSelectable(items, count, index)) return index;
            }
            return -1;
        }

        i32 NavigatedCursor(const RadioGroupItem* items, u32 count, i32 cursor, const Input::NavigateInfo& nav)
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

        // Space reaches an active control as the navigation root's activation, which nothing takes
        // once the control owns the keys, so the group claims it itself.
        bool TakeSpace()
        {
            const Input::ActionHandle activate = Input::Builtins::Get().Activate;
            bool pressed = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->Action != activate) continue;
                pressed |= evt->KeyPhase == ::Input::KeyPhase::Press;
                ConsumeEvent(evt);
            }
            return pressed;
        }

        // The dot keeps the circle's parity so it centres on whole pixels.
        f32 DotDiameter(u16 circle)
        {
            i32 dot = max(4, (i32)(circle * 3 + 4) / 8);
            if ((dot & 1) != (circle & 1)) dot += 1;
            return (f32)dot;
        }

        void RenderRadioItem(Element* item)
        {
            auto& data = item->DataAs<RadioItemResult>();
            const Rect32 content = item->Geometry.ContentRect;
            const i32 circle = data.CircleSize;
            // The padding reserves the circle's slot ahead of the label.
            const i32 left = content.Left - item->Layout.Gap - circle;
            const i32 top = content.Top + max(0, content.Bottom - content.Top - circle) / 2;
            const Rect32 box = { left, top, left + circle, top + circle };
            const u16 radius = (u16)(circle / 2);

            const Color fill = Animate(&data.Fill, data.Selected ? data.SelectedColor : Theme::GetColor(Theme::ColorToken::SurfaceMuted), Motion::State);
            const Color edge = data.Selected ? data.SelectedColor : Chrome::EdgeColor(Chrome::Edge::Control);
            const Border bw = ControlBorder();
            Renderer::DrawBorder(box, fill, edge, bw.Left, bw.Top, bw.Right, bw.Bottom, radius, radius, radius, radius);

            // The row is the target, so the circle reacts wherever the pointer is on it.
            Chrome::DrawStateOverlays(item, box, radius);

            const f32 dotT = Animate(&data.Dot, data.Selected ? 1.0f : 0.0f, Motion::State);
            if (dotT > 0.01f)
            {
                // Against the selected fill rather than the animating one, as Checkbox's mark is.
                const f32 dot = DotDiameter(data.CircleSize) * (0.5f + 0.5f * dotT);
                const Color dotColor = Chrome::ContentOn(data.SelectedColor).ScaleAlpha(dotT);
                Renderer::FillEllipse((f32)(box.Left + box.Right) * 0.5f, (f32)(box.Top + box.Bottom) * 0.5f, dot * 0.5f, dot * 0.5f, dotColor);
            }

            // The group holds the keyboard focus, so it rings the item the arrow keys are on.
            const Element* group = data.Cursor ? GetElement(data.Group) : nullptr;
            if (group) Chrome::DrawFocusRing(item->Geometry.BorderRect, item->Style.CornerRadius, group->State.FocusT);
        }

        Size32 MeasureRadioItem(LayoutNode* node, Constraints)
        {
            const auto& data = AsElement(node)->DataAs<RadioItemResult>();
            return { 0, data.CircleSize };
        }

        // An item is one clickable row, with the circle RenderRadioItem paints in its leading padding.
        ElementOptions ItemOptions(ComponentSize size, u16 circle, u16 gap, bool disabled, bool groupDisabled)
        {
            ElementOptions item = ElementOptions{}
                                      .Horizontal()
                                      .AlignItems(AlignItems::Center)
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .MinHeight(ControlMinHeight(size))
                                      .Gap(gap)
                                      .Padding(Padding((u16)(circle + gap), 0, 0, 0))
                                      .Clickable()
                                      .Hoverable()
                                      .SuppressHoverOverlay()
                                      .SuppressPressedOverlay()
                                      .Disabled(disabled)
                                      .SetCursor(Cursor::Hand);
            item.Style.RenderBackground = RenderRadioItem;
            item.Style.MeasureContent = MeasureRadioItem;
            // A disabled group already dims as a whole.
            if (groupDisabled) item.Style.Opacity = 1.0f;
            return item;
        }
    } // namespace

    Json::Value RadioItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        return value;
    }

    Json::Value RadioGroupResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeNumber(data.Selected));
        Json::ObjectSet(arena, &value, S("value"), CaptureString(arena, data.Value));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        return value;
    }

    RadioGroupResult RadioGroup(const SChar* id, const RadioGroupItem* items, u32 count, i32 selected, const RadioGroupOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const CheckboxMetrics metrics = GetCheckboxMetrics(size, fontSize);
        const Color selectedColor = options._SelectedColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
        const Color fontColor = options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text));
        const u16 itemGap = ComponentGap(size);

        const bool horizontal = options.Layout.Direction.Or(Direction::Vertical) == Direction::Horizontal;
        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Vertical()
                                      .AlignItems(horizontal ? AlignItems::Center : AlignItems::Start)
                                      .Gap(horizontal ? Sp(Theme::Spacing::L) : 0);
        ElementOptions rootOpts = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        rootOpts.Behavior.KeyboardActivatable = options.Behavior.KeyboardActivatable.Or(options.Behavior.KeyboardFocusable.Or(true));
        rootOpts.Behavior.SuppressKeyboardFocusRing = true;

        Element& root = BeginContainer<RadioGroupResult>(id, rootOpts);
        auto& data = root.DataAs<RadioGroupResult>();
        const bool groupDisabled = root.Behavior.Disabled;
        const bool focused = root.State.KeyboardFocus != KeyboardFocusState::None;

        i32 next = selected >= 0 && selected < (i32)count ? selected : -1;
        // The focus rests on the selection; with none, on wherever the keys last left it, or the first.
        i32 cursor = next;
        if (!IsSelectable(items, count, cursor)) cursor = focused && IsSelectable(items, count, data.Cursor) ? data.Cursor : EdgeCursor(items, count, false);

        Element** built = count ? (Element**)SArena_Alloc(GetArena(), sizeof(Element*) * count, alignof(Element*)) : nullptr;
        for (u32 i = 0; i < count; ++i)
        {
            const bool itemDisabled = groupDisabled || items[i].Disabled;
            Element& item = BeginContainer<RadioItemResult>(KeyedID(S("__item"), i), ItemOptions(size, metrics.Box, itemGap, itemDisabled, groupDisabled));
            auto& itemData = item.DataAs<RadioItemResult>();
            itemData.Label = CopyFrameString(items[i].Label);
            itemData.SelectedColor = selectedColor;
            itemData.Group = root.ID;
            itemData.CircleSize = metrics.Box;
            if (!SString_IsEmpty(items[i].Label)) Text(S("__label"), items[i].Label, TextOptions::Of(options).FontColor(fontColor).FontSize(fontSize));
            const ElementResult itemResult = EndContainer();
            built[i] = &item;

            if (!itemDisabled && itemResult.Activated())
            {
                next = (i32)i;
                cursor = (i32)i;
            }
        }

        const ElementResult base = EndContainer();

        if (!groupDisabled && base.IsKeyboardActive())
        {
            const i32 moved = NavigatedCursor(items, count, cursor, base.Navigate);
            if (moved != cursor && IsSelectable(items, count, moved))
            {
                cursor = moved;
                next = moved;
            }
            if ((TakeSpace() || base.Submitted) && IsSelectable(items, count, cursor)) next = cursor;
        }

        // The items were built before the keys were read, so they take the outcome now.
        for (u32 i = 0; i < count; ++i)
        {
            auto& itemData = built[i]->DataAs<RadioItemResult>();
            itemData.Selected = (i32)i == next;
            itemData.Cursor = (i32)i == cursor;
            built[i]->Behavior.Selected = (i32)i == next;
        }

        data.Selected = next;
        data.Cursor = cursor;
        data.Count = count;
        data.Value = next >= 0 ? CopyFrameString(items[next].Label) : SString{};

        RadioGroupResult result = MakeResult<RadioGroupResult>(base);
        result.Selected = next;
        result.Changed = next != selected;
        return result;
    }
}