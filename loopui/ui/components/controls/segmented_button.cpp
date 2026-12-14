#include "loopui/pch.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/item_scope.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::SegmentedButton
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

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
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

    struct BuildFrame : Internal::ItemScope<Item>
    {
        const bool* Selection = nullptr;
        Padding Insets = {};
        u16 Radius = 0;
        u16 Gap = 0;
        Color ActiveBg = {};
        Color ActiveFont = {};
        Color InactiveFont = {};
        bool Focusable = false;
        bool Disabled = false;
        i32 TabStop = -1;
        i32 Clicked = -1;
    };

    namespace
    {
        Element& BeginTrack(const SChar* id, const Item* items, u32 count, i32 activeIndex, const bool* selectedMulti, const Options& options)
        {
            S_FAIL_IF(count && !items);
            const ComponentSize size = EffectiveComponentSize(options._Size);
            ComponentMetrics metrics = GetComponentMetrics(size);
            u16 cr = ControlCornerRadius(size);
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
            const i32 tabStop = (resolvedActive >= 0 && (u32)resolvedActive < count && !items[resolvedActive].Disabled) ? resolvedActive : firstEnabled;

            Element& root = BeginContainer<Result>(id, outerOpts);
            auto& data = root.DataAs<Result>();
            data.ActiveIndex = resolvedActive;
            data.Items = count ? SArena_PushArrayRaw<Item>(GetArena(), count) : nullptr;
            for (u32 i = 0; i < count; ++i) data.Items[i] = { CopyFrameString(items[i].Label), items[i].Icon, items[i].Disabled };
            auto& f = Internal::BeginItems<Result, BuildFrame>(root, items, count, options.Text, size);
            f.Selection = selectedMulti;
            f.Insets = segPad;
            f.Radius = tileCR;
            f.Gap = metrics.Gap;
            f.ActiveBg = activeBg;
            f.ActiveFont = activeFont;
            f.InactiveFont = inactiveFont;
            f.Focusable = options.Behavior.KeyboardFocusable.Or(true);
            f.Disabled = options.Behavior.Disabled.Or(false);
            f.TabStop = tabStop;
            return root;
        }
    }

    Element& Begin(const SChar* id, const Item* items, u32 count, i32 activeIndex, const Options& options)
    {
        return BeginTrack(id, items, count, activeIndex, nullptr, options);
    }

    Element& BeginMulti(const SChar* id, const Item* items, u32 count, const bool* selected, const Options& options)
    {
        return BeginTrack(id, items, count, -1, selected, options);
    }

    Element& BeginItem(u32 i)
    {
        const auto& f = Internal::Items<Result>();
        const bool itemDisabled = f.At(i).Disabled || f.Disabled;
        const bool isActive = f.Selection ? f.Selection[i] : (i32)i == GetCurrentParent()->DataAs<Result>().ActiveIndex;
        ElementOptions segOpts = {};
        segOpts.Layout.Width = SizeFit();
        segOpts.Layout.Direction = FlexDirection::Row;
        segOpts.Layout.JustifyContent = JustifyContent::Center;
        segOpts.Layout.AlignItems = AlignItems::Center;
        segOpts.Layout.Padding = f.Insets;
        segOpts.Layout.ColumnGap = f.Gap;
        segOpts.Layout.FlexGrow = 1;
        segOpts.Style.BorderRadius = BorderRadius(f.Radius);
        segOpts.Style.RenderForeground = RenderSegmentForeground;
        segOpts.Behavior.MouseClickable = true;
        segOpts.Behavior.Hoverable = true;
        segOpts.Behavior.KeyboardFocusable = !itemDisabled && f.Focusable;
        segOpts.Behavior.Disabled = itemDisabled;
        segOpts.Behavior.SkipTabOrder = (i32)i != f.TabStop;
        segOpts.Style.Cursor = itemDisabled ? Cursor::Arrow : Cursor::Hand;
        if (f.Disabled) segOpts.Style.Opacity = 1.0f;

        if (isActive)
        {
            segOpts.Style.BackgroundColor = f.ActiveBg;
            segOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::Quiet);
            if (f.ActiveBg.A == 255) segOpts.BoxShadow(Theme::Shadow(Theme::Elevation::Control));
            segOpts.Behavior.Selected = true;
        }
        else
        {
            segOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::None);
        }

        return BeginContainer<ItemResult>(KeyedID(S("__segment"), i), segOpts);
    }

    ItemResult EndItem()
    {
        const auto segment = MakeResult<ItemResult>(EndContainer());
        auto& f = Internal::Items<Result>();
        if (!segment.Box->Behavior.Disabled && segment.Activated()) f.Clicked = (i32)f.Next;
        ++f.Next;
        return segment;
    }

    ItemResult BuildItem(u32 index)
    {
        const auto& f = Internal::Items<Result>();
        const Element& segment = BeginItem(index);
        const Item& item = f.Items[index];
        const Color color = f.Text.FontColor.Or(segment.Behavior.Selected ? f.ActiveFont : f.InactiveFont);
        const u16 size = f.Text.FontSize.Or((u16)Theme::FontSize());
        if (item.Icon) Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(color).FontSize(size));
        if (!SString_IsEmpty(item.Label)) Text(S("__label"), item.Label, f.LabelOptions().FontColor(color).FontSize(size));
        return EndItem();
    }

    Result End()
    {
        const i32 clicked = Internal::FinishItems<Result>().Clicked;
        Result result = MakeResult<Result>(EndContainer());
        result.ClickedIndex = clicked;
        return result;
    }

    Result Build(const SChar* id, const Item* items, u32 count, i32 activeIndex, const Options& options)
    {
        if (!count) return {};
        Begin(id, items, count, activeIndex, options);
        for (u32 i = 0; i < count; ++i) BuildItem(i);
        return End();
    }

    Result BuildMulti(const SChar* id, const Item* items, u32 count, const bool* selected, const Options& options)
    {
        if (!count) return {};
        BeginMulti(id, items, count, selected, options);
        for (u32 i = 0; i < count; ++i) BuildItem(i);
        return End();
    }
}
