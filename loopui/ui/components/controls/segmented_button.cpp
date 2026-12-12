#include "loopui/pch.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        void RenderSegmentForeground(Element* element)
        {
            Color color = element->Style.BorderColor;
            if (color.A > 0)
            {
                BorderRadius cr = element->Style.BorderRadius;
                Border border = ControlBorder();
                Renderer::DrawBorder(element->Geometry.BorderRect, {}, color, border.Left, border.Top, border.Right, border.Bottom,
                    cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
            }
            DefaultRenderForeground(element);
        }
    }

    Json::Value SegmentedButtonResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("activeIndex"), Json::MakeNumber(data.ActiveIndex));
        Json::Value items = Json::MakeArray(arena, data.Count);
        for (u32 i = 0; i < data.Count; ++i)
        {
            const auto& item = data.Items[i];
            Json::Value captured = Json::MakeObject(arena, 3);
            if (item.Label.Data && SString_Length(item.Label)) Json::ObjectSet(arena, &captured, S("label"), CaptureString(arena, item.Label));
            if (item.Icon) Json::ObjectSet(arena, &captured, S("icon"), CaptureIcon(arena, item.Icon));
            Json::ObjectSet(arena, &captured, S("disabled"), Json::MakeBool(item.Disabled));
            Json::ArrayPush(arena, &items, captured);
        }
        Json::ObjectSet(arena, &value, S("items"), items);
        return value;
    }

    namespace
    {
        SegmentedButtonResult SegmentedButtonImpl(const SChar* id, SegmentedButtonItem* items, u32 count, i32 activeIndex,
            const bool* selectedMulti, const SegmentedButtonOptions& options)
        {
            SegmentedButtonResult result = {};
            if (count == 0) return result;

            ComponentSize size = EffectiveComponentSize(options._Size);
            ComponentMetrics metrics = GetComponentMetrics(size);
            u16 cr = ControlCornerRadius(size);
            u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
            u16 trackInset = CollectionSurfaceInset(size);

            Padding segPad = metrics.Insets;
            segPad.Top = segPad.Top > trackInset ? segPad.Top - trackInset : 0;
            segPad.Bottom = segPad.Bottom > trackInset ? segPad.Bottom - trackInset : 0;

            f32 segmentHeight = ComputeControlHeightNoBorder(segPad);
            u16 tileCR = min(CornerRadiusForHeight(segmentHeight), cr);

            Color activeBg = options._ActiveBgColor.Or(Theme::GetColor(Theme::ColorToken::SurfaceControl));
            Color activeFont = options._ActiveFontColor.Or(Theme::GetColor(Theme::ColorToken::Text));
            Color inactiveFont = options._InactiveFontColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary));

            ElementOptions trackDefaults = ElementOptions{}
                                               .Width(SizeFit())
                                               .Height(SizeFit())
                                               .Row()
                                               .AlignItems(AlignItems::Stretch)
                                               .Padding(Padding(trackInset))
                                               .BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceSunken))
                                               .Border(ControlBorder())
                                               .BorderColor(Chrome::EdgeColor(Chrome::Edge::Control))
                                               .BorderRadius(BorderRadius(cr));

            if (!options.Layout.Height.Set)
            {
                trackDefaults.Layout.MinHeight = ControlMinHeight(size, options.Layout.Border.Or(ControlBorder()));
            }

            ElementOptions outerOpts = MergeElementOptions(options, trackDefaults);
            outerOpts.Layout.ColumnGap = trackInset;
            outerOpts.Behavior.ArrowNav = outerOpts.Behavior.ArrowNav.Or(ArrowNav::Horizontal);

            i32 resolvedActive = selectedMulti ? -1 : activeIndex;
            i32 firstEnabled = -1;
            for (u32 i = 0; i < count; ++i)
            {
                if (selectedMulti && selectedMulti[i] && resolvedActive < 0) resolvedActive = (i32)i;
                if (!items[i].Disabled && firstEnabled < 0) firstEnabled = (i32)i;
            }
            const bool groupDisabled = options.Behavior.Disabled.Or(false);
            const i32 tabStop = (resolvedActive >= 0 && (u32)resolvedActive < count && !items[resolvedActive].Disabled) ? resolvedActive : firstEnabled;

            Element& root = BeginContainer<SegmentedButtonResult>(id, outerOpts);
            auto& data = root.DataAs<SegmentedButtonResult>();
            data.Count = count;
            data.ActiveIndex = resolvedActive;
            data.Items = SArena_PushArrayRaw<SegmentedButtonItem>(GetArena(), count);
            for (u32 i = 0; i < count; ++i) data.Items[i] = { CopyFrameString(items[i].Label), items[i].Icon, items[i].Disabled };
            {
                for (u32 i = 0; i < count; i++)
                {
                    const bool isActive = selectedMulti ? selectedMulti[i] : ((i32)i == activeIndex);
                    const bool itemDisabled = groupDisabled || items[i].Disabled;

                    ElementOptions segOpts = {};
                    segOpts.Layout.Width = SizeFit();
                    segOpts.Layout.Direction = FlexDirection::Row;
                    segOpts.Layout.JustifyContent = JustifyContent::Center;
                    segOpts.Layout.AlignItems = AlignItems::Center;
                    segOpts.Layout.Padding = segPad;
                    segOpts.Layout.ColumnGap = metrics.Gap;
                    segOpts.Layout.FlexGrow = 1;
                    segOpts.Style.BorderRadius = BorderRadius(tileCR);
                    segOpts.Style.RenderForeground = RenderSegmentForeground;
                    segOpts.Behavior.MouseClickable = true;
                    segOpts.Behavior.Hoverable = true;
                    segOpts.Behavior.KeyboardFocusable = !itemDisabled && options.Behavior.KeyboardFocusable.Or(true);
                    segOpts.Behavior.Disabled = itemDisabled;
                    segOpts.Behavior.SkipTabOrder = (i32)i != tabStop;
                    segOpts.Style.Cursor = itemDisabled ? Cursor::Arrow : Cursor::Hand;
                    if (groupDisabled) segOpts.Style.Opacity = 1.0f;

                    if (isActive)
                    {
                        segOpts.Style.BackgroundColor = activeBg;
                        segOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::Quiet);
                        if (activeBg.A == 255) segOpts.BoxShadow(Theme::Shadow(Theme::Elevation::Control));
                        segOpts.Behavior.Selected = true;
                    }
                    else
                    {
                        segOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::None);
                    }

                    Color fontColor = options.Text.FontColor.Or(isActive ? activeFont : inactiveFont);

                    BeginContainer<SegmentedButtonItemResult>(KeyedID(S("__segment"), i), segOpts);
                    {
                        if (items[i].Icon)
                        {
                            Icon(S("__icon"), items[i].Icon, IconOptions{}.FontColor(fontColor).FontSize(fontSize));
                        }

                        if (items[i].Label.Data && items[i].Label.Data->Length > 0)
                        {
                            Text(S("__label"), items[i].Label, TextOptions::Of(options).FontColor(fontColor).FontSize(fontSize));
                        }
                    }
                    ElementResult segResult = EndContainer();

                    if (!itemDisabled && segResult.Activated()) result.ClickedIndex = (i32)i;
                }
            }
            SegmentedButtonResult completed = MakeResult<SegmentedButtonResult>(EndContainer());
            completed.ClickedIndex = result.ClickedIndex;
            return completed;
        }
    }

    SegmentedButtonResult SegmentedButton(const SChar* id, SegmentedButtonItem* items, u32 count, i32 activeIndex,
        const SegmentedButtonOptions& options)
    {
        return SegmentedButtonImpl(id, items, count, activeIndex, nullptr, options);
    }

    SegmentedButtonResult SegmentedButtonMulti(const SChar* id, SegmentedButtonItem* items, u32 count, const bool* selected,
        const SegmentedButtonOptions& options)
    {
        return SegmentedButtonImpl(id, items, count, -1, selected, options);
    }
}
