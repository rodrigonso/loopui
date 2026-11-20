#include "loopui/pch.h"
#include "loopui/ui/components/segmented_button.h"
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
            Json::Value captured = Json::MakeObject(arena, 2);
            if (item.Label.Data && SString_Length(item.Label)) Json::ObjectSet(arena, &captured, S("label"), CaptureString(arena, item.Label));
            if (item.Icon) Json::ObjectSet(arena, &captured, S("icon"), CaptureIcon(arena, item.Icon));
            Json::ArrayPush(arena, &items, captured);
        }
        Json::ObjectSet(arena, &value, S("items"), items);
        return value;
    }

    SegmentedButtonResult SegmentedButton(const SChar* id, SegmentedButtonItem* items, u32 count, i32 activeIndex,
        const SegmentedButtonOptions& options)
    {
        SegmentedButtonResult result = {};
        if (count == 0) return result;

        ComponentSize size = EffectiveComponentSize(options._Size);
        ComponentMetrics metrics = GetComponentMetrics(size);
        u16 cr = ControlCornerRadius(size);
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        // Shared with list and tree views so a segmented track and a list inset match.
        u16 trackInset = CollectionSurfaceInset(size);

        // Absorb the track inset out of the segment's own padding so the track still totals
        // the height of a plain button.
        Padding segPad = metrics.Insets;
        segPad.Top = segPad.Top > trackInset ? segPad.Top - trackInset : 0;
        segPad.Bottom = segPad.Bottom > trackInset ? segPad.Bottom - trackInset : 0;

        // A segment is a control in its own right, so it rounds against its own height. Strictly
        // concentric nesting would subtract the inset from the track radius, but that inset is
        // most of a Small radius and flattened the tile to square. Capped so a tile can never
        // read rounder than the track enclosing it.
        f32 segmentHeight = ComputeControlHeightNoBorder(segPad);
        u16 tileCR = min(CornerRadiusForHeight(segmentHeight), cr);

        Color activeBg = options._ActiveBgColor.Or(Theme::GetColor(Theme::ColorToken::Selection));
        Color activeFont = options._ActiveFontColor.Or(Theme::GetColor(Theme::ColorToken::Text));
        Color inactiveFont = options._InactiveFontColor.Or(Theme::GetColor(Theme::ColorToken::Text));

        // Track: painted like a neutral button, padded so the active tile sits inset from its edges.
        const Chrome::Paint track = Chrome::FillFor(Chrome::Emphasis::Neutral);
        ElementOptions trackDefaults = ElementOptions{}
                                           .Width(SizeFit())
                                           .Height(SizeFit())
                                           .Row()
                                           .AlignItems(AlignItems::Stretch)
                                           .Padding(Padding(trackInset))
                                           .BackgroundColor(track.Fill)
                                           .Border(ControlBorder())
                                           .BorderColor(track.Outline)
                                           .BorderRadius(BorderRadius(cr));

        // The absorbed track inset already makes the track total a plain button's height; the
        // floor holds that true when trackInset exceeds the padding it is taken out of.
        if (!options.Layout.Height.Set)
        {
            trackDefaults.Layout.MinHeight = ControlMinHeight(size, options.Layout.Border.Or(ControlBorder()));
        }

        ElementOptions outerOpts = MergeElementOptions(static_cast<const ElementOptions&>(options), trackDefaults);
        outerOpts.Layout.ColumnGap = trackInset;

        Element& root = BeginContainer<SegmentedButtonResult>(id, outerOpts);
        auto& data = root.DataAs<SegmentedButtonResult>();
        data.Count = count;
        data.ActiveIndex = activeIndex;
        data.Items = (SegmentedButtonItem*)SArena_Alloc(GetArena(), sizeof(SegmentedButtonItem) * count, alignof(SegmentedButtonItem));
        for (u32 i = 0; i < count; ++i) data.Items[i] = { CopyFrameString(items[i].Label), items[i].Icon };
        {
            for (u32 i = 0; i < count; i++)
            {
                bool isActive = ((i32)i == activeIndex);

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
                segOpts.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
                segOpts.Style.Cursor = Cursor::Hand;

                if (isActive)
                {
                    segOpts.Style.BackgroundColor = activeBg;
                    segOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::Quiet);
                    segOpts.Behavior.Selected = true;
                }
                else
                {
                    segOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::None);
                }

                Color fontColor = options.Text.FontColor.Or(isActive ? activeFont : inactiveFont);

                BeginContainer(KeyedID(S("__segment"), i), segOpts);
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

                if (segResult.Activated()) result.ClickedIndex = (i32)i;
            }
        }
        SegmentedButtonResult completed = MakeResult<SegmentedButtonResult>(EndContainer());
        completed.ClickedIndex = result.ClickedIndex;
        return completed;
    }
}
