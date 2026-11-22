#include "loopui/pch.h"
#include "loopui/ui/components/tabs/tabs_internal.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/runtime.h"

namespace UI::Tabs
{
    namespace
    {
        constexpr u16 c_minTabWidthDesign = 140;
        constexpr u16 c_shrinkTabWidthDesign = 96;
        constexpr u16 c_maxLabelWidthDesign = 144;
        constexpr u16 c_railWidthDesign = 180;

        constexpr u64 c_hoverHoldUs = 200000;

        void RailUpdateHoverExpand(State* state, const Options& options, bool isVertical)
        {
            if (!isVertical || !options._Collapsed || !options._AutoExpandOnHover)
            {
                state->HoverChangeSinceUs = 0;
                state->HoverExpandActive = 0;
                return;
            }

            const bool cursorOverBar = state->BarWasMouseOver != 0;
            const bool isExpanded = state->HoverExpandActive != 0;

            if (cursorOverBar == isExpanded)
            {
                state->HoverChangeSinceUs = 0;
                return;
            }

            const u64 now = Runtime::GetFrameTimeUs();
            if (!state->HoverChangeSinceUs) state->HoverChangeSinceUs = now;
            const u64 elapsed = now - state->HoverChangeSinceUs;
            if (elapsed >= c_hoverHoldUs)
            {
                state->HoverExpandActive = cursorOverBar ? 1 : 0;
                state->HoverChangeSinceUs = 0;
            }
            else
            {
                Runtime::RequestFrameAfter(c_hoverHoldUs - elapsed);
            }
        }

        void RailResolveWidth(State* state, const Options& options, bool isVertical, u16 expandedWidth, u16 collapsedWidth, BarMetrics* out)
        {
            if (!isVertical)
            {
                out->RailWidth = expandedWidth;
                out->RenderCollapsed = false;
                return;
            }

            const bool wantCollapsed = options._Collapsed && !state->HoverExpandActive;
            f32 width = Animate(&state->CollapseAnim, (f32)(wantCollapsed ? collapsedWidth : expandedWidth), Motion::Expand);
            out->RailWidth = (u16)width;

            f32 collapseT = 0.0f;
            if (expandedWidth > collapsedWidth)
            {
                collapseT = min(max(((f32)expandedWidth - width) / (f32)(expandedWidth - collapsedWidth), 0.0f), 1.0f);
            }
            out->RenderCollapsed = (collapseT >= 0.5f);
        }

        u16 CoverStripLeadingInset(const Options& options, u16 tabRadius, ComponentSize size)
        {
            Margin contentMargin = options.Content.Margin.Or(Margin{});
            u16 contentRadius = options.Content.BorderRadius ? (u16)max(options.Content.BorderRadius->TopLeft, options.Content.BorderRadius->BottomLeft) : ControlCornerRadius(size);
            return (u16)(contentMargin.Left + contentRadius + tabRadius);
        }

        BorderRadius ResolveTabCornerRadius(const Options& options, const BarMetrics& m, bool isActive)
        {
            const u16 r = m.BorderRadius;
            const bool isVertical = m.TabAxis.Vertical;

            BorderRadius fallback;
            if (!m.ShowCoverStrip || (isVertical && !isActive)) fallback = BorderRadius(r);
            else if (isVertical) fallback = BorderRadius(r, 0, 0, r);
            else fallback = BorderRadius(r, r, 0, 0);

            if (!isActive) return options.Tab.BorderRadius.Or(fallback);
            if (options.Tab.ActiveCornerRadius) return *options.Tab.ActiveCornerRadius;
            if (options.Tab.BorderRadius)
            {
                return m.ShowCoverStrip ? CoverStripCornerRadius(*options.Tab.BorderRadius, m.TabAxis) : *options.Tab.BorderRadius;
            }
            return fallback;
        }

        void RenderTabBackground(Element* element)
        {
            auto* rd = &element->DataAs<TabResult>();

            const BorderRadius cr = element->Style.BorderRadius;
            auto fill = [&](Color color)
            { Renderer::FillRect(element->Geometry.BorderRect, color, cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft); };

            fill(element->Style.BackgroundColor);

            if (rd->IsLifted) fill(Theme::GetColor(Theme::ColorToken::Hover));
        }

        Color ResolveTabBackground(const Options& options, const BarMetrics& m, bool isActive, bool isLifted, TabResult::Data* rd)
        {
            Color bg = isActive ? options.Tab.ActiveBackgroundColor.Or(DefaultTabContentBackground()) : options.Tab.BackgroundColor.Or(Color{});

            if (isLifted && bg.A < 255)
            {
                rd->IsLifted = true;
                return options.Bar.BackgroundColor.Or(Theme::GetColor(Theme::ColorToken::Surface));
            }
            return bg;
        }

        ElementOptions ResolveTabElementOptions(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isTabStop, bool isLifted, Color tabBg, BorderRadius radius)
        {
            const bool isVertical = m.TabAxis.Vertical;
            const bool collapsed = m.RenderCollapsed;

            Padding pad = m.TabPad;
            if (isVertical && !collapsed && item.Icon)
            {
                Renderer::InlineMetrics tw = Renderer::MeasureIcon(item.Icon, m.TabIconSize);
                if (m.TabHeight > tw.Natural.Width) pad.Left = SquareIconInset(m.TabHeight, tw.Natural.Width);
            }

            return ElementOptions{}
                .Margin(options.Tab.Margin.Or(Margin{}))
                .FlexDirection(FlexDirection::Row)
                .AlignItems(AlignItems::Center)
                .RenderBackground(RenderTabBackground)
                .BackgroundColor(tabBg)
                .BorderRadius(radius)
                .Layer(isLifted   ? Layer::Drag
                       : isActive ? Layer::Raised
                                  : Layer::Normal)
                .Clickable()
                .Hoverable()
                .Selected(isActive)
                .SuppressHoverOverlay(isActive)
                .SuppressPressedOverlay(isActive)
                .Draggable(options._AllowReorder || options._AllowTearOut)
                .KeyboardFocusable(options.Behavior.KeyboardFocusable.Or(true))
                .SkipTabOrder(!isTabStop)
                .Disabled(m.Disabled)
                .Padding(collapsed ? Padding(0) : pad)
                .Width(!isVertical ? SizePixels(m.MinTabWidth)
                       : collapsed ? SizePixels(m.TabHeight)
                                   : SizeFill())
                .Height(collapsed ? SizePixels(m.TabHeight) : SizeFit())
                .MinWidth(isVertical ? Size{} : SizePixels(m.ShrinkTabWidth))
                .MinHeight(collapsed ? Size{} : SizePixels(m.TabHeight))
                .FlexShrink(isVertical ? (u8)0 : (u8)1)
                .Overflow(isVertical ? Overflow::Visible : Overflow::Hidden)
                .JustifyContent(collapsed ? JustifyContent::Center : JustifyContent::SpaceBetween);
        }

        void BuildCollapsedTabBody(const Item& item, const BarMetrics& m, Color iconColor)
        {
            if (item.Icon)
            {
                Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(iconColor).FontSize(m.TabIconSize));
                return;
            }

            const SChar* labelChars = SString_Cstr(item.Label);
            u32 labelLen = SString_IsEmpty(item.Label) ? 0 : SString_Length(item.Label);
            SChar firstChar = u'?';
            for (u32 c = 0; c < labelLen; c++)
            {
                if (!SChar_IsSpaceAscii(labelChars[c]))
                {
                    firstChar = (SChar)SChar_ToUpperAscii(labelChars[c]);
                    break;
                }
            }
            SChar glyph[2] = { firstChar, u'\0' };
            Text(S("__glyph"), SString_Make(GetArena(), 2, glyph, 1), TextOptions{}.Width(SizeFit()).Height(SizeFit()).FontSize(m.TabIconSize).FontColor(iconColor).TextWrap(TextWrap::NoWrap));
        }

        void BuildExpandedTabBody(const Options& options, const BarMetrics& m, const Item& item, Color labelColor, Color iconColor, TabBuildResult* out)
        {
            const bool hasIcon = (bool)item.Icon;

            BeginContainer(S("__tabs_lbl"), ElementOptions{}
                                                .Width(SizePixels(0))
                                                .Height(SizeFit())
                                                .MaxWidth(SizePixels(m.MaxLabelWidth))
                                                .FlexGrow(1)
                                                .FlexDirection(FlexDirection::Row)
                                                .AlignItems(AlignItems::Center)
                                                .Gap(hasIcon ? m.LabelGap : (u16)0)
                                                .Overflow(Overflow::Hidden));
            {
                if (hasIcon)
                {
                    Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(iconColor).FontSize(m.TabIconSize).FlexShrink(0));
                }
                Text(S("__label"), item.Label, TextOptions{}
                                     .Height(SizeFit())
                                     .TextOverflow(options.Tab.TextOverflow.Or(Renderer::TextOverflow::Ellipsis))
                                     .FontColor(labelColor).TextWrap(TextWrap::NoWrap));
            }
            EndContainer();

            if (!options._ShowCloseButtons || !item.Closable) return;

            UI::ButtonOptions closeOpts =
                UI::ButtonOptions{}
                    .Ghost()
                    .Padding(m.ClosePad)
                    .Margin(Margin(0, 0, 0, m.TabPad.Right))
                    .BorderRadius(options.CloseButton.BorderRadius.Or(BorderRadius(Theme::Sp(Theme::Spacing::XXS))))
                    .FlexShrink(0)
                    .AlignSelf(AlignSelf::Center)
                    .FontColor(options.CloseButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                    .FontSize(m.CloseIconSize)
                    .KeyboardFocusable(false)
                    .Disabled(m.Disabled);
            out->CloseClicked = IconButton(S("__tabs_close"), IconId::Close, closeOpts).Activated();
        }
    }

    Color DefaultTabContentBackground() { return Theme::GetColor(Theme::ColorToken::Background); }

    static void FitTabsToPinnedHeight(u16 barHeight, u16 contentMinHeight, Padding* barPad, Padding* tabPad)
    {
        u16 room = barHeight > barPad->Bottom ? (u16)(barHeight - barPad->Bottom) : 0;

        if (room < (u16)(contentMinHeight + tabPad->Top + tabPad->Bottom))
        {
            u16 slack = room > contentMinHeight ? (u16)(room - contentMinHeight) : 0;
            tabPad->Top = (u16)(slack / 2);
            tabPad->Bottom = (u16)(slack - tabPad->Top);
        }

        u16 tabHeight = (u16)(contentMinHeight + tabPad->Top + tabPad->Bottom);
        barPad->Top = room > tabHeight ? (u16)(room - tabHeight) : 0;
    }

    static Padding DefaultBarPadding(const Padding& insets, u16 gap, bool isVertical)
    {
        return isVertical ? Padding((u16)(insets.Top + gap), 0, insets.Top, insets.Left) : Padding(insets.Top, (u16)(insets.Left + gap), 0, (u16)(insets.Left + gap));
    }

    u16 TabHeight(Opt<ComponentSize> size) { return (u16)ComputeControlHeight(EffectiveComponentSize(size)); }

    u16 DefaultBarHeight(Opt<ComponentSize> size)
    {
        const ComponentMetrics spec = GetComponentMetrics(EffectiveComponentSize(size));
        const Padding barPad = DefaultBarPadding(spec.Insets, spec.Gap, false);

        return (u16)(barPad.Top + barPad.Bottom + TabHeight(size));
    }

    BarMetrics ResolveBarMetrics(State* state, const Options& options)
    {
        const bool isVertical = (options._Orientation == Orientation::Vertical);
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics spec = GetComponentMetrics(size);
        const Padding insets = spec.Insets;

        BarMetrics m;
        m.TabAxis = Axis(options._Orientation);
        m.Disabled = options.Behavior.Disabled.Or(false);
        m.ShowCoverStrip = options._ShowCoverStrip;
        m.ThemeInsets = insets;

        m.Gap = options.Bar.Gap.Or(spec.Gap);
        m.LabelGap = spec.Gap;
        m.BorderRadius = ControlCornerRadius(size);
        m.MinTabWidth = options.Tab.HorizontalMinWidth.Or(Sp(c_minTabWidthDesign));
        m.ShrinkTabWidth = min(m.MinTabWidth, options.Tab.HorizontalShrinkWidth.Or(Sp(c_shrinkTabWidthDesign)));
        m.MaxLabelWidth = options.Tab.MaxLabelWidth.Or(Sp(c_maxLabelWidthDesign));
        m.TabIconSize = options.Tab.IconSize.Or((u16)Theme::FontSize());
        m.CloseIconSize = options.CloseButton.IconSize.Or(Em(Theme::Type::Caption));
        m.NewTabIconSize = options.NewTabButton.IconSize.Or(Sp(Theme::Spacing::L));
        m.TabContentMinHeight = (u16)ComputeControlHeightNoPadding();

        const Renderer::InlineMetrics closeIcon = Renderer::MeasureIcon(IconId::Close, m.CloseIconSize);
        m.ClosePad = options.CloseButton.Padding.Or(FitAffixPadding(closeIcon.Natural.Width, closeIcon.LineBox.Height, insets.Top, m.TabContentMinHeight));
        const Renderer::InlineMetrics newTabIcon = Renderer::MeasureIcon(options.NewTabButton.Icon, m.NewTabIconSize);
        m.NewTabPad = options.NewTabButton.Padding.Or(SquareIconPadding(newTabIcon.Natural.Width, newTabIcon.LineBox.Height, insets.Top));

        m.BarPad = options.Bar.Padding.Or(options.Layout.Padding.Or(DefaultBarPadding(insets, m.Gap, isVertical)));
        m.TabPad = options.Tab.Padding.Or(insets);

        if (!isVertical)
        {
            if (m.ShowCoverStrip)
            {
                u16 minLeading = CoverStripLeadingInset(options, m.BorderRadius, size);
                if (m.BarPad.Left < minLeading) m.BarPad.Left = minLeading;
            }
            if (options.Bar.Height)
            {
                FitTabsToPinnedHeight(*options.Bar.Height, m.TabContentMinHeight, &m.BarPad, &m.TabPad);
            }
        }

        if (options._ShowCloseButtons && !options.Tab.Padding)
        {
            u16 closeBox = (u16)(closeIcon.LineBox.Height + m.ClosePad.Top + m.ClosePad.Bottom + c_controlBorderFrame);
            u16 centringSlack = m.TabContentMinHeight > closeBox ? (u16)((m.TabContentMinHeight - closeBox) / 2u) : (u16)0;
            m.TabPad.Right = min(m.TabPad.Right, (u16)(m.TabPad.Top + centringSlack));
        }

        m.TabHeight = (u16)(m.TabContentMinHeight + m.TabPad.Top + m.TabPad.Bottom);

        RailUpdateHoverExpand(state, options, isVertical);
        RailResolveWidth(state, options, isVertical, options.Bar.VerticalWidth.Or(Sp(c_railWidthDesign)), options.Bar.CollapsedWidth.Or((u16)(m.TabHeight + m.BarPad.Left + m.BarPad.Right)), &m);

        return m;
    }

    Element& OpenBar(const Options& options, const BarMetrics& m)
    {
        const bool isVertical = m.TabAxis.Vertical;

        ElementOptions o = ElementOptions{}
                               .Padding(Padding(0, m.BarPad.Right, m.BarPad.Bottom, m.BarPad.Left))
                               .Gap(m.Gap)
                               .Layer(Layer::Raised);

        o = isVertical ? o.Width(SizePixels(m.RailWidth)).Height(SizeFill()).FlexDirection(FlexDirection::Column).Overflow(Overflow::Visible)
                       : o.Width(SizeFill())
                             .Height(options.Bar.Height ? SizePixels(*options.Bar.Height) : SizeFit())
                             .FlexDirection(FlexDirection::Row)
                             .AlignItems(AlignItems::Center)
                             .Overflow(Overflow::Hidden);

        o.Style.BackgroundColor = options.Bar.BackgroundColor;
        o.Style.Material = options.Bar.Material;
        o.Style.Opacity = 1.0f;

        if (options._BarRightClickable) o.Behavior.MouseClickable = true;

        o.Behavior.KeyboardNavRootX = !isVertical;
        o.Behavior.KeyboardNavRootY = isVertical;
        o.Behavior.KeyboardNavRootTransparent = true;
        o.Behavior.Disabled = m.Disabled;

        return BeginContainer(S("__tabs_bar"), o);
    }

    Element& OpenList(const BarMetrics& m)
    {
        ElementOptions o =
            m.TabAxis.Vertical
                ? ElementOptions{}.FlexDirection(FlexDirection::Column).AlignItems(AlignItems::Start).Overflow(Overflow::Auto).HideScrollbar().Width(SizeFill()).Height(SizePixels(0))
                : ElementOptions{}.FlexDirection(FlexDirection::Row).Height(SizeFit()).AlignSelf(AlignSelf::End).Overflow(Overflow::Auto).HideScrollbar();

        return BeginContainer(S("__tabs_scroll"), o.Padding(Padding(m.BarPad.Top, 0, 0, 0)).Gap(m.Gap).FlexGrow(m.TabAxis.Vertical ? 1 : 0));
    }

    TabBuildResult BuildTab(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isTabStop, bool isLifted, f32 opacity)
    {
        TabResult::Data frame = {};

        TabBuildResult out;
        Color tabBg = ResolveTabBackground(options, m, isActive, isLifted, &frame);
        BorderRadius radius = ResolveTabCornerRadius(options, m, isActive);

        ElementOptions tabOpts = ResolveTabElementOptions(options, m, item, isActive, isTabStop, isLifted, tabBg, radius);
        if (opacity < 1.0f) tabOpts.Style.Opacity = opacity;

        Element& tabElement = BeginContainer<TabResult>(KeyedID(S("__tabs_item"), item.StableID), tabOpts);
        auto& data = tabElement.DataAs<TabResult>();
        out.Fresh = !data.Built;
        data.Built = true;
        data.Label = CopyFrameString(item.Label);
        data.Key = item.StableID;
        data.Selected = isActive;
        data.Closable = item.Closable;
        data.IsLifted = frame.IsLifted;
        {
            Color labelColor = isActive ? options.Tab.ActiveTextColor.Or(Theme::GetColor(Theme::ColorToken::Text)) : options.Tab.TextColor.Or(Theme::GetColor(Theme::ColorToken::Text));
            Color iconColor = isActive ? options.Tab.ActiveIconColor.Or(options.Tab.IconColor.Or(labelColor)) : options.Tab.IconColor.Or(labelColor);

            if (m.RenderCollapsed)
            {
                BuildCollapsedTabBody(item, m, iconColor);
            }
            else
            {
                BuildExpandedTabBody(options, m, item, labelColor, iconColor, &out);
            }
        }
        ElementResult res = EndContainer();

        out.ID = tabElement.ID;
        out.Clicked = res.Activated();
        out.RightClicked = res.MouseClicked(MouseButton::Right);
        out.MiddleClicked = res.MouseClicked(MouseButton::Middle);
        out.DragStarted = res.DragStarted();
        out.DragEnded = res.DragEnded();
        out.RemoveKey = options._ShowCloseButtons && item.Closable && !m.Disabled && res.KeyboardFocus != KeyboardFocusState::None && TakeRemoveKey();
        return out;
    }

    ElementResult BuildNewTabButton(const Options& options, const BarMetrics& m)
    {
        UI::ButtonOptions o = UI::ButtonOptions{}
                                  .Ghost()
                                  .BorderRadius(options.NewTabButton.BorderRadius.Or(BorderRadius(m.BorderRadius)))
                                  .FontColor(options.NewTabButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                                  .FontSize(m.NewTabIconSize)
                                  .FlexShrink(0)
                                  .KeyboardFocusable(options.Behavior.KeyboardFocusable.Or(true))
                                  .Disabled(m.Disabled);
        if (!m.TabAxis.Vertical)
        {
            o.Padding(m.NewTabPad).AlignSelf(AlignSelf::Center);
        }
        else
        {
            const bool collapsed = m.RenderCollapsed;
            const Padding inset = m.ThemeInsets;
            o.Padding(options.NewTabButton.Padding.Or(collapsed ? Padding(inset.Top) : Padding(inset.Top, inset.Top, inset.Top, inset.Left)))
                .Margin(collapsed ? Margin{} : Margin(0, Theme::Sp(Theme::Spacing::XS), 0, 0))
                .Border(Border{ 0 })
                .Width(collapsed ? SizeFit() : SizeFill())
                .AlignSelf(collapsed ? AlignSelf::Center : AlignSelf::Auto)
                .JustifyContent(collapsed ? JustifyContent::Center : JustifyContent::Start);
        }
        return IconButton(S("__tabs_newtab"), options.NewTabButton.Icon, o);
    }

    bool ScrollTabIntoView(ElementID listID, ElementID tabID, Axis axis)
    {
        Element* list = GetElement(listID);
        Element* tab = GetElement(tabID);
        if (!list || !tab) return false;

        const Rect32 view = list->Geometry.ContentRect;
        const i32 viewSize = axis.MainEnd(view) - axis.MainStart(view);
        if (viewSize <= 0) return false;
        if (!list->Internal.Scrollable) return true;

        const i32 scrolled = (i32)(axis.Vertical ? list->Scroll.TargetY : list->Scroll.TargetX);
        const i32 start = axis.MainStart(tab->Geometry.BorderRect) - axis.MainStart(view);
        const i32 end = axis.MainEnd(tab->Geometry.BorderRect) - axis.MainStart(view);
        i32 target = scrolled;
        if (start < scrolled) target = start;
        else if (end > scrolled + viewSize) target = end - viewSize;
        if (target != scrolled) ScrollTo(listID, axis.Vertical ? Transform32{ 0, target } : Transform32{ target, 0 });
        return true;
    }
}
