#pragma once
#include "loopui/ui/animations.h"
#include "loopui/ui/settings.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/theme.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/runtime.h"

// What a component needs to implement itself, as opposed to what ui.h gives anyone using one.
// Component headers include ui.h and stay lean for the apps that consume them; component
// implementations include this and get the option merging, sizing and overlay animation that
// only a component author has any use for.
//
// Naming, so a new metric lands somewhere predictable:
//
//   Component*  a property of a ComponentSize itself — its padding, its gap, the size that a
//               caller's Opt<> resolves to. Anything with a size reads these, control or not:
//               badges, app bars and modals all size against them.
//   Control*    a property of THE canonical control box — its height, its frame, its corner
//               radius. These describe the thing a button, a text field and a collection row
//               all agree to be, which is what lets them line up beside each other.
//   Collection* a property of a list, tree, table or menu — its row and item insets.
//
//   Design*     design pixels: constexpr, resolvable with no live state, and the authored value
//   c_*Design   a theme cannot change. Suffixed on constants that measure something in that
//               space (c_minSurfaceInsetDesign); prefixed on the two that define the space
//               itself (c_designFontSize, c_designLineHeight).
//   Compute*    physical pixels, measured live: needs the renderer's text metrics, so it is
//               neither constexpr nor available to a tool without a renderer. DesignControlHeight
//               and ComputeControlHeight are the same quantity in the two spaces.
//   Effective*  after a caller's override, the ambient element style and the config default have
//               all been resolved.
//
// Verb-first (Make, Merge, Resolve, Tick, Clamp) does work or mutates its argument; noun-first is
// a pure query. A Get* prefix is used only where the bare noun would collide with its own type.

namespace UI
{
    using Theme::c_designFontSize;
    using Theme::Em;
    using Theme::Sp;

    inline constexpr u16 c_controlBorderWidth = 1;
    inline constexpr u16 c_controlBorderFrame = 2 * c_controlBorderWidth;

    // Insets rather than Padding because a field cannot take the name of the type it holds
    // without shadowing the Padding constructor inside this struct's own scope.
    struct ComponentMetrics
    {
        Padding Insets;
        u16 Gap;
    };

    struct DesignMetrics
    {
        u16 H, V, Gap;
    };

    // The one place the per-size design pixels live. Padding, gaps and corner radii all read
    // from it, so a size cannot end up scaled on one axis and not the other.
    inline constexpr DesignMetrics c_sizeMetrics[(u32)ComponentSize::Count] = {
        { Theme::Spacing::S, Theme::Spacing::XXS, Theme::Spacing::XS }, // Small
        { Theme::Spacing::M, Theme::Spacing::XS, Theme::Spacing::S },   // Medium
        { Theme::Spacing::ML, Theme::Spacing::S, Theme::Spacing::M },   // Large
    };

    // One line of text at the design font size. Only ever a denominator: using the design value
    // rather than the measured line height keeps a radius identical across font families and
    // resolvable without a live renderer.
    inline constexpr u16 c_designLineHeight = 18;

    inline constexpr u16 DesignControlHeight(ComponentSize size)
    {
        return (u16)(c_designLineHeight + c_controlBorderFrame + 2 * c_sizeMetrics[(u32)size].V);
    }

    namespace Internal
    {
        // For an element that holds the caller's content, after it becomes the parent: pushes the
        // component size and text style its options set, and marks it for its End to pop.
        void ApplyInheritedStyle(Element& element, const ElementOptions& options);
    }

    inline ComponentSize EffectiveComponentSize(Opt<ComponentSize> explicitSize)
    {
        ComponentSize configDefault = Settings::GetDefaultComponentSize();
        return explicitSize.Or(GetInheritedStyle().Size).Or(configDefault);
    }

    inline ComponentMetrics GetComponentMetrics(ComponentSize size)
    {
        const DesignMetrics& m = c_sizeMetrics[(u32)size];
        return { Padding(Theme::Sp(m.V), Theme::Sp(m.H)), Theme::Sp(m.Gap) };
    }

    inline Padding ComponentPadding(ComponentSize size) { return GetComponentMetrics(size).Insets; }

    inline u16 ComponentGap(ComponentSize size) { return GetComponentMetrics(size).Gap; }

    struct CheckboxMetrics
    {
        u16 Box, Glyph;
    };

    // A checkbox box is an inline square set beside a line of text, so it sizes against the font
    // like the glyphs it sits with. Design pixels made it a control instead: authored against the
    // control height rather than the text on it, the Medium box came out taller than its own line
    // — 20 against 18 — so wherever the box shares a frame with a label it fills the content row
    // edge to edge and reads as a frame drawn around a checkbox rather than a checkbox set beside
    // a word. Capping it against the measured line box only keeps it from setting the height; a
    // cap is not a size.
    //
    // These are a side and a mark height, not type sizes, which is why they are their own
    // multipliers rather than Theme::Type tokens — the same reason a spinner carries its own
    // diameters. The pair is held together so the mark keeps roughly three fifths of the box at
    // every step, and one table still serves Checkbox and CheckboxButton so the painted box
    // cannot drift between them.
    struct CheckboxScale
    {
        f32 Box, Glyph;
    };

    inline constexpr CheckboxScale c_checkboxScaleEm[(u32)ComponentSize::Count] = {
        { 0.90f, 0.56f }, // Small
        { 1.05f, 0.63f }, // Medium
        { 1.20f, 0.80f }, // Large
    };

    // The font size is the one the component resolved for its own label, so a checkbox set beside
    // larger text grows with it rather than against the ambient size. Zero takes the ambient one.
    inline CheckboxMetrics GetCheckboxMetrics(ComponentSize size, u16 fontSize = 0)
    {
        const CheckboxScale& m = c_checkboxScaleEm[(u32)size];
        const f32 font = (f32)(fontSize > 0 ? fontSize : (u16)Theme::FontSize());
        return { (u16)(font * m.Box), (u16)(font * m.Glyph) };
    }

    // A theme authors one radius and it describes a Medium control. Handing that same number to
    // every size makes roundness a function of how tall the control happens to be — a pill when
    // Small, square when Large. Everything below rescales it so the ratio holds.

    inline u16 CornerRadiusForHeight(f32 heightPixels)
    {
        u16 base = Theme::ControlRadius();
        if (base == 0) return 0;

        // Both terms are font-scaled, so the font cancels and only the size ratio survives.
        f32 reference = (f32)Theme::Sp(DesignControlHeight(ComponentSize::Medium));
        if (reference <= 0.0f || heightPixels <= 0.0f) return base;

        u16 scaled = (u16)((f32)base * heightPixels / reference + 0.5f);
        return scaled > 0 ? scaled : 1;
    }

    inline u16 ControlCornerRadius(ComponentSize size) { return CornerRadiusForHeight((f32)Theme::Sp(DesignControlHeight(size))); }

    // Past half the shorter side the two arcs meeting on that side overlap and the radius stops
    // meaning anything. Components that paint into a box they measured themselves clamp here.
    inline u16 ClampCornerRadius(u16 radius, f32 width, f32 height)
    {
        f32 limit = (width < height ? width : height) / 2.0f;
        if (limit <= 0.0f) return 0;
        return (f32)radius < limit ? radius : (u16)limit;
    }

    // A square swatch that sits inline with text — a checkbox box — rounds against its own side
    // rather than a control height, so it never reads rounder than the control hosting it.
    inline u16 SquareCornerRadius(f32 side) { return ClampCornerRadius(CornerRadiusForHeight(side), side, side); }

    inline Corners InnerClipRadii(const Element* element)
    {
        if (!element) return {};

        const Corners radii = element->Style.BorderRadius;
        const Edges border = element->Layout.Border;

        auto inner = [](u16 radius, u16 edgeA, u16 edgeB) -> u16
        {
            const u16 inset = max(edgeA, edgeB);
            return radius > inset ? (u16)(radius - inset) : (u16)0;
        };

        return {
            inner(radii.TopLeft, border.Left, border.Top),
            inner(radii.TopRight, border.Right, border.Top),
            inner(radii.BottomRight, border.Right, border.Bottom),
            inner(radii.BottomLeft, border.Left, border.Bottom),
        };
    }

    inline Border ControlBorder() { return Border(c_controlBorderWidth); }

    inline Padding CollectionItemPadding() { return Padding(Theme::Sp(Theme::Spacing::XXS), Theme::Sp(Theme::Spacing::S)); }

    inline Padding CollectionRowPadding() { return Padding(0, CollectionItemPadding().Left); }

    inline u16 CollectionItemGap() { return Theme::Sp(Theme::Spacing::M); }

    // Every rect edge snaps to the physical pixel grid independently, so at a fractional DPI
    // scale a one-design-pixel gap lands on one or two physical pixels depending purely on where
    // the element falls — a 100% swing, seen as one side of a nested surface hugging the edge
    // while the opposite side clears it. Two design pixels halve that error into something even.
    inline constexpr u16 c_minSurfaceInsetDesign = 2;

    // How far a child surface sits inside the surface containing it: half a control's vertical
    // padding, so it clears the container edge by the same amount it clears its siblings. Halved
    // in design pixels and scaled once — halving the already-scaled value truncated the inset
    // away entirely below roughly a 14px font.
    inline u16 CollectionSurfaceInset(ComponentSize size)
    {
        const u16 design = (u16)(c_sizeMetrics[(u32)size].V / 2);
        return Theme::Sp(design > c_minSurfaceInsetDesign ? design : c_minSurfaceInsetDesign);
    }

    inline f32 ComputeControlLineHeight() { return (f32)Renderer::MeasureInlineLineHeight(); }

    // Inline measurements do not depend on layout constraints.
    struct InlineContent
    {
        Renderer::InlineMetrics Metrics;
        u8 Resolved : 1;
    };

    template <typename ResolveFn> inline const Renderer::InlineMetrics& ResolveInlineContent(InlineContent* content, ResolveFn&& resolve)
    {
        if (!content->Resolved)
        {
            content->Metrics = resolve();
            content->Resolved = 1;
        }
        return content->Metrics;
    }

    inline Size32 InlineLayoutSize(LayoutNode* node, const Renderer::InlineMetrics& metrics, Constraints constraints,
        BaselineAnchor anchor = BaselineAnchor::Center)
    {
        SetContentBaseline(node, metrics.Baseline, metrics.LineBox.Height, anchor);
        // Clamped to the offer, so a line that has too little room is cut, unless the offer asks
        // for its min-content size: a line is only narrower than itself by being cut.
        if (constraints.MinContent) return { (u32)metrics.LineBox.Width, (u32)metrics.LineBox.Height };
        return { min((u32)metrics.LineBox.Width, constraints.MaxWidth), min((u32)metrics.LineBox.Height, constraints.MaxHeight) };
    }

    inline BaselineAnchor BaselineAnchorOf(Renderer::TextAlign align)
    {
        switch (align)
        {
        case Renderer::TextAlign::TopLeft:
        case Renderer::TextAlign::TopCenter:
        case Renderer::TextAlign::TopRight:
            return BaselineAnchor::Top;
        case Renderer::TextAlign::BottomLeft:
        case Renderer::TextAlign::BottomCenter:
        case Renderer::TextAlign::BottomRight:
            return BaselineAnchor::Bottom;
        case Renderer::TextAlign::MiddleLeft:
        case Renderer::TextAlign::Center:
        case Renderer::TextAlign::MiddleRight:
            return BaselineAnchor::Center;
        }
        return BaselineAnchor::Center;
    }

    // THE control height, minus the border. For the few surfaces that do not carry the standard
    // one-pixel frame on both edges, and for callers that add back the frame they actually draw.
    inline f32 ComputeControlHeightNoBorder(Padding padding) { return ComputeControlLineHeight() + (f32)padding.Top + (f32)padding.Bottom; }

    // The overload taking a padding is for a part whose inset is not the size's own — a segmented
    // button's tile, whose padding is what the track's inset leaves it — so the formula still
    // lives in one place rather than being respelled around a local value.
    inline f32 ComputeControlHeightNoBorder(ComponentSize size) { return ComputeControlHeightNoBorder(GetComponentMetrics(size).Insets); }

    // THE control height, minus the padding: what a control must be tall enough for before its
    // own inset is added. A tab measures its content against this to decide how much padding an
    // affix may take without setting the tab's height.
    inline f32 ComputeControlHeightNoPadding() { return ComputeControlLineHeight() + (f32)c_controlBorderFrame; }

    // THE control height. Every control that carries a ComponentSize is this tall — a button, a
    // text field, a combo trigger, a checkbox, a tab, and the collection rows that seat them —
    // so that anything can sit beside anything else and line up. 24, 28 and 32 design pixels.
    //
    // A control does not re-derive this. Assembling `line height + padding + border` by hand
    // reaches the same number only while the content measures exactly the ambient strut, and
    // silently drifts the moment a component carries its own font size or family. Components
    // state `Height(SizeFit())` for growth and pin ControlMinHeight() as the floor instead.
    inline f32 ComputeControlHeight(ComponentSize size)
    {
        Padding padding = GetComponentMetrics(size).Insets;
        return ComputeControlHeightNoPadding() + (f32)padding.Top + (f32)padding.Bottom;
    }

    // The floor a control pins so it can never come out shorter than the canonical height.
    // A floor rather than an exact height because content that genuinely needs more room — a
    // multi-line field, a wrapped label, an oversized icon — has to grow rather than clip.
    //
    // The border argument is the frame the control actually reserves, which is the standard one
    // on both edges unless the caller trimmed an edge away: a filter field that drops its top
    // border to butt against the list below it is a control height minus that pixel, and a floor
    // that assumed the full frame would push it past the space its owner reserved for it.
    //
    // Returns a Size, not a height, because its only destination is .MinHeight().
    inline Size ControlMinHeight(ComponentSize size, Border border = ControlBorder())
    {
        return SizePixels((u16)(ComputeControlHeightNoBorder(size) + (f32)(border.Top + border.Bottom) + 0.5f));
    }

    // Half a control's vertical padding, for a caller that insets a row's content by hand — a
    // menu row whose height is intrinsic rather than fixed, or a band stacked inside a taller
    // row. This is not a row height: a collection row is a control height and already carries
    // that padding, so adding this on top of one counts the same space twice. Halved in design
    // pixels and scaled once, like CollectionSurfaceInset — halving the already-scaled value
    // truncates the padding away entirely below roughly a 14px font.
    inline constexpr u16 DesignRowVerticalPadding(ComponentSize size) { return (u16)(c_sizeMetrics[(u32)size].V / 2); }

    inline u16 RowVerticalPadding(ComponentSize size) { return Theme::Sp(DesignRowVerticalPadding(size)); }

    // Badges and chips read as small, quiet hints (key-caps, status tags), a step smaller than a
    // component's normal text at the same ComponentSize, unlike Button and Checkbox, which keep
    // the full text size and scale only their padding.
    inline u16 BadgeFontSize(ComponentSize size)
    {
        switch (size)
        {
        case ComponentSize::Small: return Em(Theme::Type::Small);
        case ComponentSize::Large: return Em(Theme::Type::Body);
        default: return Em(Theme::Type::Compact);
        }
    }

    inline ElementOptions MergeElementOptions(const ElementOptions& caller, const ElementOptions& defaults)
    {
        ElementOptions result = caller;

        result.Layout.Margin = caller.Layout.Margin.Or(defaults.Layout.Margin);
        result.Layout.Padding = caller.Layout.Padding.Or(defaults.Layout.Padding);
        result.Layout.Border = caller.Layout.Border.Or(defaults.Layout.Border);
        result.Layout.Width = caller.Layout.Width.Or(defaults.Layout.Width);
        result.Layout.Height = caller.Layout.Height.Or(defaults.Layout.Height);
        result.Layout.MaxWidth = caller.Layout.MaxWidth.Or(defaults.Layout.MaxWidth);
        result.Layout.MaxHeight = caller.Layout.MaxHeight.Or(defaults.Layout.MaxHeight);
        result.Layout.MinWidth = caller.Layout.MinWidth.Or(defaults.Layout.MinWidth);
        result.Layout.MinHeight = caller.Layout.MinHeight.Or(defaults.Layout.MinHeight);
        result.Layout.RowGap = caller.Layout.RowGap.Or(defaults.Layout.RowGap);
        result.Layout.ColumnGap = caller.Layout.ColumnGap.Or(defaults.Layout.ColumnGap);
        result.Layout.Inset = caller.Layout.Inset.Or(defaults.Layout.Inset);
        result.Layout.FlexGrow = caller.Layout.FlexGrow.Or(defaults.Layout.FlexGrow);
        result.Layout.FlexShrink = caller.Layout.FlexShrink.Or(defaults.Layout.FlexShrink);
        result.Layout.Direction = caller.Layout.Direction.Or(defaults.Layout.Direction);
        result.Layout.JustifyContent = caller.Layout.JustifyContent.Or(defaults.Layout.JustifyContent);
        result.Layout.AlignItems = caller.Layout.AlignItems.Or(defaults.Layout.AlignItems);
        result.Layout.AlignSelf = caller.Layout.AlignSelf.Or(defaults.Layout.AlignSelf);
        result.Layout.AlignContent = caller.Layout.AlignContent.Or(defaults.Layout.AlignContent);
        result.Layout.Overflow = caller.Layout.Overflow.Or(defaults.Layout.Overflow);
        result.Layout.Position = caller.Layout.Position.Or(defaults.Layout.Position);
        result.Layout.Wrap = caller.Layout.Wrap.Or(defaults.Layout.Wrap);
        result.Layout.Reverse = caller.Layout.Reverse.Or(defaults.Layout.Reverse);

        result.Style.BackgroundColor = caller.Style.BackgroundColor.Or(defaults.Style.BackgroundColor);
        result.Style.BorderColor = caller.Style.BorderColor.Or(defaults.Style.BorderColor);
        result.Style.BorderRadius = caller.Style.BorderRadius.Or(defaults.Style.BorderRadius);
        result.Style.Opacity = caller.Style.Opacity.Or(defaults.Style.Opacity);
        result.Style.Material = caller.Style.Material.Or(defaults.Style.Material);
        result.Style.Shadow = caller.Style.Shadow.Or(defaults.Style.Shadow);

        result.Text.FontColor = caller.Text.FontColor.Or(defaults.Text.FontColor);
        result.Text.FontSize = caller.Text.FontSize.Or(defaults.Text.FontSize);
        result.Text.FontFamily = caller.Text.FontFamily ? caller.Text.FontFamily : defaults.Text.FontFamily;
        result.Text.StyleFlags = caller.Text.StyleFlags.Or(defaults.Text.StyleFlags);
        result.Text.Overflow = caller.Text.Overflow.Or(defaults.Text.Overflow);
        result.Text.Alignment = caller.Text.Alignment.Or(defaults.Text.Alignment);
        result.Text.Wrapping = caller.Text.Wrapping.Or(defaults.Text.Wrapping);

        result.Behavior.Hoverable = caller.Behavior.Hoverable.Or(defaults.Behavior.Hoverable);
        result.Behavior.Draggable = caller.Behavior.Draggable.Or(defaults.Behavior.Draggable);
        result.Behavior.HideScrollbar = caller.Behavior.HideScrollbar.Or(defaults.Behavior.HideScrollbar);
        result.Behavior.MouseClickable = caller.Behavior.MouseClickable.Or(defaults.Behavior.MouseClickable);
        result.Behavior.Droppable = caller.Behavior.Droppable.Or(defaults.Behavior.Droppable);
        result.Behavior.KeyboardFocusable = caller.Behavior.KeyboardFocusable.Or(defaults.Behavior.KeyboardFocusable);
        result.Behavior.KeyboardActivatable = caller.Behavior.KeyboardActivatable.Or(defaults.Behavior.KeyboardActivatable);
        if (caller.Behavior.KeyboardFocusable.Set && !caller.Behavior.KeyboardFocusable.Value
            && !(caller.Behavior.KeyboardActivatable.Set && caller.Behavior.KeyboardActivatable.Value))
        {
            result.Behavior.KeyboardActivatable = false;
        }
        result.Behavior.KeyboardNavRootX = caller.Behavior.KeyboardNavRootX.Or(defaults.Behavior.KeyboardNavRootX);
        result.Behavior.KeyboardNavRootY = caller.Behavior.KeyboardNavRootY.Or(defaults.Behavior.KeyboardNavRootY);
        result.Behavior.KeyboardNavRootTransparent = caller.Behavior.KeyboardNavRootTransparent.Or(defaults.Behavior.KeyboardNavRootTransparent);
        result.Behavior.Disabled = caller.Behavior.Disabled.Or(defaults.Behavior.Disabled);
        result.Behavior.Selected = caller.Behavior.Selected.Or(defaults.Behavior.Selected);
        result.Behavior.SuppressHoverOverlay = caller.Behavior.SuppressHoverOverlay.Or(defaults.Behavior.SuppressHoverOverlay);
        result.Behavior.SuppressPressedOverlay = caller.Behavior.SuppressPressedOverlay.Or(defaults.Behavior.SuppressPressedOverlay);
        result.Behavior.SuppressKeyboardFocusRing = caller.Behavior.SuppressKeyboardFocusRing.Or(defaults.Behavior.SuppressKeyboardFocusRing);
        result.Behavior.KeyboardCapture = caller.Behavior.KeyboardCapture.Or(defaults.Behavior.KeyboardCapture);

        result.Style.Cursor = caller.Style.Cursor.Or(defaults.Style.Cursor);

        result._Size = caller._Size.Or(defaults._Size);
        result.Style.Layer = caller.Style.Layer.Or(defaults.Style.Layer);

        return result;
    }

    // One of a component's texts: what the caller asked of it, over what the component draws it
    // with.
    inline TextOptions MergeTextOptions(const TextOptions& caller, const TextOptions& defaults)
    {
        TextOptions result(MergeElementOptions(caller, defaults));
        // A text the caller aligns sits at its own width, as `align-self` makes a block do on the
        // web: one that fills its parent's width has nowhere to be aligned to.
        if (caller.Layout.AlignSelf && !caller.Layout.Width && result.Layout.Width.Or(SizeFit()).Kind == SizeKind::Fill) result.Layout.Width = SizeFit();
        return result;
    }

    // Whether options say nothing of the element's box, surface or reach: all they ask can be met
    // by drawing text, with no element to hold it.
    inline bool OnlyText(const ElementOptions& o)
    {
        const ElementLayout& l = o.Layout;
        const ElementStyleOptions& s = o.Style;
        const ElementBehaviorOptions& b = o.Behavior;
        const bool layout = l.Margin || l.Padding || l.Border || l.Width || l.Height || l.MaxWidth || l.MaxHeight || l.MinWidth || l.MinHeight ||
                            l.RowGap || l.ColumnGap || l.Inset || l.FlexGrow || l.FlexShrink || l.Direction || l.JustifyContent || l.AlignItems ||
                            l.AlignSelf || l.AlignContent || l.Overflow || l.Position || l.Wrap || l.Reverse;
        const bool style = s.RenderBackground || s.RenderForeground || s.Cursor || s.Layer || s.MeasureContent || s.BackgroundColor || s.BorderColor ||
                           s.BorderRadius || s.Opacity || s.Material || s.Shadow;
        const bool behavior = b.Hoverable || b.Draggable || b.HideScrollbar || b.MouseClickable || b.Droppable || b.KeyboardFocusable ||
                              b.KeyboardActivatable || b.KeyboardNavRootX || b.KeyboardNavRootY || b.KeyboardNavRootTransparent || b.Disabled ||
                              b.Selected || b.SuppressHoverOverlay || b.SuppressPressedOverlay || b.SuppressKeyboardFocusRing || b.KeyboardCapture;
        return !layout && !style && !behavior;
    }

    // Widens the element data a component was built from into its own Result type.
    template <typename T> inline T MakeResult(const ElementResult& base, const Element* root)
    {
        S_FAIL_IF(!root || !root->Is<T>(), S("Component result does not match its root type"));
        T result = {};
        static_cast<ElementResult&>(result) = base;
        return result;
    }

    template <typename T> inline T MakeResult(const ElementResult& base) { return MakeResult<T>(base, base.Box); }

    struct OverlayAnim
    {
        AnimFloat Opacity;
        AnimFloat Scale;
    };

    // A floating layer grows in over enterMs and shrinks out over Motion::Exit. The fade scales
    // the opacity the panel was built with, so a translucent panel fades to its own opacity.
    inline bool TickOverlayAnim(OverlayAnim* a, Element* panel, bool freshOpen, bool wantClose, f32 enterMs)
    {
        if (freshOpen)
        {
            *a = {};
            a->Opacity.Initialized = true;
            a->Opacity.Value = 0.0f;
            a->Opacity.Target = 0.0f;
            a->Scale.Initialized = true;
            a->Scale.Value = Motion::EnterScale;
            a->Scale.Target = Motion::EnterScale;
        }

        f32 opacityTarget = wantClose ? 0.0f : 1.0f;
        f32 scaleTarget = wantClose ? Motion::EnterScale : 1.0f;
        f32 ms = wantClose ? Motion::Exit : enterMs;
        panel->Style.Opacity *= Animate(&a->Opacity, opacityTarget, ms, Easing::EaseOut);
        f32 scale = Animate(&a->Scale, scaleTarget, ms, Easing::EaseOut);
        panel->VisualTransform.ScaleX = scale;
        panel->VisualTransform.ScaleY = scale;

        // The layer is still built this frame; the next one drops it.
        const bool closed = wantClose && a->Opacity.Finished && a->Scale.Finished;
        if (closed) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        return closed;
    }
}
