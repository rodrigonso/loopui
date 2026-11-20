#include "loopui/pch.h"
#include "loopui/ui/components/chip.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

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

        // A ghost close button inside the label's line. Its glyph is a step down from the label so
        // the button fits that line and a removable chip is no taller than a plain one. Not a tab
        // stop: Backspace and Delete on the focused chip do the same.
        bool RemoveButton(ComponentSize size, u16 fontSize, const SChar* fontFamily, Color content, bool disabled)
        {
            const u16 iconSize = (u16)((f32)fontSize * Theme::Type::Caption / Theme::Type::Compact + 0.5f);
            const Renderer::InlineMetrics icon = Renderer::MeasureIcon(IconId::Close, iconSize);
            const u16 lineHeight = Renderer::MeasureInlineLineHeight(fontFamily, fontSize);
            const Padding pad = FitAffixPadding(icon.Natural.Width, icon.LineBox.Height, Theme::Sp(Theme::Spacing::XXS), lineHeight);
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

        // Backspace or Delete while the chip holds keyboard focus. Read off the queue after the
        // chip has built, because only then does it know it has focus.
        bool TakeRemoveKey()
        {
            bool taken = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->Semantics.Kind != Input::Semantic::Edit) continue;
                if (evt->Semantics.Op != Input::EditOp::Delete || evt->KeyPhase == ::Input::KeyPhase::Release) continue;
                ConsumeEvent(evt);
                taken = true;
            }
            return taken;
        }
    } // namespace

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

    u16 ChipHeight(ComponentSize size)
    {
        const u16 lineHeight = Renderer::MeasureInlineLineHeight(nullptr, BadgeFontSize(size));
        return (u16)(lineHeight + 2 * RowVerticalPadding(size) + c_controlBorderFrame);
    }

    ChipResult Chip(const SChar* id, SString label, const ChipOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        // A chip given a selection, by Selectable or by Selected, is a selectable chip.
        const bool selectable = options._Selectable || (bool)options.Behavior.Selected;
        const bool selected = selectable && options.Behavior.Selected.Or(false);
        const Chrome::Paint paint = ChipPaint(selected);
        const u16 fontSize = options.Text.FontSize.Or(BadgeFontSize(size));
        const Color content = options.Text.FontColor.Or(paint.Content);
        const u16 padV = RowVerticalPadding(size);

        // The remove button brings its own inset, so the chip's trailing edge gives it less.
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

        ElementOptions co = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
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

            Text(S("__label"), label, TextOptions::Of(options).FontColor(content).FontSize(fontSize).TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis)));

            if (options._Removable) removeClicked = RemoveButton(size, fontSize, options.Text.FontFamily, content, disabled);
        }

        ChipResult result = MakeResult<ChipResult>(EndContainer());
        const bool removeKey = options._Removable && !disabled && result.KeyboardFocus != KeyboardFocusState::None && TakeRemoveKey();
        result.Removed = removeClicked || removeKey;
        result.Toggled = selectable && result.Activated();
        result.Selected = result.Toggled ? !selected : selected;
        return result;
    }
}
