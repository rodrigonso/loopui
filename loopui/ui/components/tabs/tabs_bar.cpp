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
        constexpr u16 c_maxLabelWidthDesign = 144;
        constexpr u16 c_railWidthDesign = 180;

        constexpr f32 c_hoverHoldMs = 200.0f;

        void RailUpdateHoverExpand(State* state, const Options& options, bool isVertical)
        {
            if (!isVertical || !options._Collapsed || !options._AutoExpandOnHover)
            {
                state->HoverHoldTimer = 0.0f;
                state->HoverExpandActive = 0;
                return;
            }

            const bool cursorOverBar = state->BarWasMouseOver != 0;
            const bool isExpanded = state->HoverExpandActive != 0;

            if (cursorOverBar == isExpanded)
            {
                state->HoverHoldTimer = 0.0f;
                return;
            }

            state->HoverHoldTimer += Runtime::GetFrameDeltaMs();
            if (state->HoverHoldTimer >= c_hoverHoldMs)
            {
                state->HoverExpandActive = cursorOverBar ? 1 : 0;
                state->HoverHoldTimer = 0.0f;
            }
            else
            {
                Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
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

        ElementOptions ResolveTabElementOptions(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isLifted, Color tabBg, BorderRadius radius)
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
                .Draggable(options._AllowReorder || options._AllowTearOut || options._AllowHostDrag)
                .KeyboardFocusable(options.Behavior.KeyboardFocusable.Or(true))
                .Disabled(m.Disabled)
                .Padding(collapsed ? Padding(0) : pad)
                .Width(!isVertical ? SizePixels(m.MinTabWidth)
                       : collapsed ? SizePixels(m.TabHeight)
                                   : SizeFill())
                .Height(collapsed ? SizePixels(m.TabHeight) : SizeFit())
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
            const bool isVertical = m.TabAxis.Vertical;
            const bool hasIcon = (bool)item.Icon;

            BeginContainer(S("__tabs_lbl"), ElementOptions{}
                                                .Width(isVertical ? SizePixels(0) : SizeFill())
                                                .Height(SizeFit())
                                                .MaxWidth(SizePixels(m.MaxLabelWidth))
                                                .FlexGrow(isVertical ? (u8)1 : (u8)0)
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
                                     .Width(SizeFill())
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
                    .Disabled(m.Disabled);
            out->CloseClicked = IconButton(S("__tabs_close"), IconId::Close, closeOpts).Activated();
        }
    }

    Color DefaultTabContentBackground() { return Theme::GetColor(Theme::ColorToken::Background); }

    void RenderTabBackground(Element* element)
    {
        auto* rd = &element->DataAs<TabResult>();

        const BorderRadius cr = element->Style.BorderRadius;
        auto fill = [&](Color color)
        { Renderer::FillRect(element->Geometry.BorderRect, color, cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft); };

        fill(element->Style.BackgroundColor);

        if (rd->IsLifted) fill(Theme::GetColor(Theme::ColorToken::Hover));
    }

    void FitTabsToPinnedHeight(u16 barHeight, u16 contentMinHeight, Padding* barPad, Padding* tabPad)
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
        RailResolveWidth(state, options, isVertical, options.Bar.VerticalWidth.Or(Sp(c_railWidthDesign)), options.Bar.CollapsedWidth.Or((u16)(m.TabHeight + 2 * m.BarPad.Left)), &m);

        return m;
    }

    Element& OpenBar(const Options& options, const BarMetrics& m)
    {
        const bool isVertical = m.TabAxis.Vertical;
        const bool collapsed = m.RenderCollapsed;

        ElementOptions o = ElementOptions{}
                               .Padding(Padding(0, collapsed ? m.BarPad.Left : m.BarPad.Right, m.BarPad.Bottom, m.BarPad.Left))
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
                ? ElementOptions{}.FlexDirection(FlexDirection::Column).AlignItems(AlignItems::Start).Overflow(Overflow::Auto).Width(SizeFill()).Height(SizePixels(0))
                : ElementOptions{}.FlexDirection(FlexDirection::Row).Height(SizeFit()).AlignSelf(AlignSelf::End).Width(SizePixels(0));

        return BeginContainer(S("__tabs_scroll"), o.Padding(Padding(m.BarPad.Top, 0, 0, 0)).Gap(m.Gap).FlexGrow(1));
    }

    TabBuildResult BuildTab(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isLifted, f32 opacity)
    {
        TabResult::Data frame = {};

        TabBuildResult out;
        Color tabBg = ResolveTabBackground(options, m, isActive, isLifted, &frame);
        BorderRadius radius = ResolveTabCornerRadius(options, m, isActive);

        ElementOptions tabOpts = ResolveTabElementOptions(options, m, item, isActive, isLifted, tabBg, radius);
        if (opacity < 1.0f) tabOpts.Style.Opacity = opacity;

        Element& tabElement = BeginContainer<TabResult>(KeyedID(S("__tabs_item"), item.StableID), tabOpts);
        auto& data = tabElement.DataAs<TabResult>();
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
        return out;
    }

    ElementResult BuildNewTabButton(const Options& options, const BarMetrics& m)
    {
        const Color iconColor = options.NewTabButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::Text));
        const BorderRadius radius = options.NewTabButton.BorderRadius.Or(BorderRadius(m.BorderRadius));

        if (!m.TabAxis.Vertical)
        {
            return IconButton(S("__tabs_newtab"), options.NewTabButton.Icon,
                UI::ButtonOptions{}
                    .Ghost()
                    .Padding(m.NewTabPad)
                    .BorderRadius(radius)
                    .FontColor(iconColor)
                    .FontSize(m.NewTabIconSize)
                    .FlexShrink(0)
                    .AlignSelf(AlignSelf::Center)
                    .Disabled(m.Disabled));
        }

        const bool collapsed = m.RenderCollapsed;
        Padding defaultPad = collapsed ? Padding(m.ThemeInsets.Top) : Padding(m.ThemeInsets.Top, m.ThemeInsets.Top, m.ThemeInsets.Top, m.ThemeInsets.Left);

        BeginContainer(S("__tabs_newtab"), ElementOptions{}
                                               .Margin(collapsed ? Margin{} : Margin(0, Theme::Sp(Theme::Spacing::XS), 0, 0))
                                               .Padding(options.NewTabButton.Padding.Or(defaultPad))
                                               .Width(collapsed ? SizeFit() : SizeFill())
                                               .Height(SizeFit())
                                               .AlignSelf(collapsed ? AlignSelf::Center : AlignSelf::Auto)
                                               .FlexDirection(FlexDirection::Row)
                                               .JustifyContent(collapsed ? JustifyContent::Center : JustifyContent::Start)
                                               .AlignItems(AlignItems::Center)
                                               .BorderRadius(radius)
                                               .Clickable()
                                               .Hoverable()
                                               .KeyboardFocusable(options.Behavior.KeyboardFocusable.Or(true))
                                               .Disabled(m.Disabled));
        {
            Icon(S("__icon"), options.NewTabButton.Icon, IconOptions{}.FontColor(iconColor).FontSize(m.NewTabIconSize));
        }
        return EndContainer();
    }

    bool RailScrollActiveIntoView(ElementID listID, ElementID activeTabID)
    {
        Element* list = GetElement(listID);
        Element* activeTab = GetElement(activeTabID);
        if (!list || !activeTab) return false;

        const i32 viewHeight = list->Geometry.ContentRect.Bottom - list->Geometry.ContentRect.Top;
        if (viewHeight <= 0) return false;
        if (!list->Internal.Scrollable) return true;

        const i32 relTop = activeTab->Geometry.BorderRect.Top - list->Geometry.ContentRect.Top;
        const i32 relBottom = relTop + (activeTab->Geometry.BorderRect.Bottom - activeTab->Geometry.BorderRect.Top);

        if (relTop < 0)
        {
            ScrollTo(listID, { .TranslateY = (i16)(list->Scroll.Transform.TranslateY + relTop) });
        }
        else if (relBottom > viewHeight)
        {
            ScrollTo(listID, { .TranslateY = (i16)(list->Scroll.Transform.TranslateY + (relBottom - viewHeight)) });
        }
        return true;
    }
}
