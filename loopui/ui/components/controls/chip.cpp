#include "loopui/pch.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        Chrome::Paint ChipPaint(bool selected)
        {
            if (!selected) return Chrome::FillFor(Chrome::Emphasis::Neutral);
            return { Theme::GetColor(Theme::ColorToken::AccentSubtle), Theme::GetColor(Theme::ColorToken::Text),
                Theme::GetColor(Theme::ColorToken::Accent) };
        }

        bool RemoveButton(ComponentSize size, u16 fontSize, const SChar* fontFamily, Color content, bool disabled)
        {
            const u16 iconSize = (u16)((f32)fontSize * Theme::Type::Caption / Theme::Type::Compact + 0.5f);
            const Renderer::InlineMetrics icon = Renderer::MeasureIcon(IconId::Close, iconSize);
            const u16 lineHeight = Renderer::MeasureInlineLineHeight({ fontFamily, fontSize });
            const Padding pad = FitAffixPadding(icon.Natural.Width, icon.LineBox.Height, Sp(Theme::Spacing::XXS), lineHeight);
            const u16 radius = ClampCornerRadius(ControlCornerRadius(size), (f32)lineHeight, (f32)lineHeight);
            return IconButton(S("__remove"), IconId::Close,
                ButtonOptions{}
                    .Ghost()
                    .Padding(pad)
                    .FontSize(iconSize)
                    .FontColor(content)
                    .BorderRadius(BorderRadius(radius))
                    .FlexShrink(0)
                    .AlignSelf(AlignSelf::Center)
                    .KeyboardFocusable(false)
                    .SuppressKeyboardFocusRing()
                    .Disabled(disabled))
                .Activated();
        }

    }

    Json::Value ChipResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        Json::ObjectSet(arena, &value, S("selectable"), Json::MakeBool(data.Selectable));
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        Json::ObjectSet(arena, &value, S("removable"), Json::MakeBool(data.Removable));
        return value;
    }

    u16 ChipHeight(Opt<ComponentSize> size)
    {
        const ComponentSize resolved = EffectiveComponentSize(size);
        const u16 lineHeight = Renderer::MeasureInlineLineHeight({ nullptr, BadgeFontSize(resolved) });
        return (u16)(lineHeight + 2 * RowVerticalPadding(resolved) + c_controlBorderFrame);
    }

    ChipResult Chip(const SChar* id, SString label, const ChipOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const bool selectable = options._Selectable || (bool)options.Behavior.Selected;
        const bool selected = selectable && options.Behavior.Selected.Or(false);
        const Chrome::Paint paint = ChipPaint(selected);
        const u16 fontSize = options.Text.FontSize.Or(BadgeFontSize(size));
        const Color content = options.Text.FontColor.Or(paint.Content);
        const u16 padV = RowVerticalPadding(size);

        const u16 padRight = options._Removable ? padV : metrics.Insets.Right;

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Padding(Padding(padV, padRight, padV, metrics.Insets.Left))
                                      .Row()
                                      .Gap(metrics.Gap)
                                      .Border(ControlBorder())
                                      .BorderColor(paint.Outline)
                                      .BackgroundColor(paint.Fill)
                                      .JustifyContent(JustifyContent::Center)
                                      .AlignItems(AlignItems::Center)
                                      .BorderRadius(BorderRadius(ControlCornerRadius(size)));

        ElementOptions co = MergeElementOptions(options, defaults);
        co.Behavior.MouseClickable = co.Behavior.MouseClickable.Or(true);
        co.Behavior.Hoverable = co.Behavior.Hoverable.Or(true);
        co.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
        co.Behavior.Selected = selected;
        co.Style.Cursor = options.Style.Cursor.Or(Cursor::Hand);

        Element& element = BeginContainer<ChipResult>(id, co);
        element.DataAs<ChipResult>() = { CopyFrameString(label), options._Icon, selectable, selected, (bool)options._Removable };

        bool removeClicked = false;
        {
            if (options._Icon) Icon(S("__icon"), options._Icon, IconOptions{}.FontColor(content).FontSize(fontSize).FlexShrink(0));

            Text(S("__label"), label,
                TextOptions::Of(options)
                    .FontColor(content)
                    .FontSize(fontSize)
                    .FlexShrink(1)
                    .MinWidth(SizePixels(0))
                    .TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis)));

            if (options._Removable) removeClicked = RemoveButton(size, fontSize, options.Text.FontFamily, content, disabled);
        }

        ChipResult result = MakeResult<ChipResult>(EndContainer());
        bool removeKey = false;
        if (options._Removable && !disabled)
            for (const KeyboardOp& op : TakeKeyboardInput(result.Box)) removeKey |= op.DeletePressed();
        result.Removed = removeClicked || removeKey;
        result.Toggled = selectable && result.Activated();
        result.Selected = result.Toggled ? !selected : selected;
        return result;
    }
}
