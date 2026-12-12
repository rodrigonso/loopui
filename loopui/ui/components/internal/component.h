#pragma once
#include "loopui/ui/settings.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/theme_internal.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    inline constexpr u16 c_controlBorderWidth = 1;
    inline constexpr u16 c_controlBorderFrame = 2 * c_controlBorderWidth;

    struct ComponentMetrics
    {
        Padding Insets;
        u16 Gap;
    };

    struct DesignMetrics
    {
        u16 H, V, Gap;
    };

    inline constexpr DesignMetrics c_sizeMetrics[(u32)ComponentSize::Count] = {
        { Theme::Spacing::M, Theme::Spacing::XXS, Theme::Spacing::XS },
        { Theme::Spacing::ML, Theme::Spacing::XS, Theme::Spacing::S },
        { 14, Theme::Spacing::S, Theme::Spacing::M },
    };

    inline constexpr u16 c_designLineHeight = 18;

    inline constexpr u16 DesignControlHeight(ComponentSize size)
    {
        return (u16)(c_designLineHeight + c_controlBorderFrame + 2 * c_sizeMetrics[(u32)size].V);
    }

    namespace Internal
    {
        // inheritOverflow also hands `options.Text.Overflow` down, for grid cells: CSS doesn't inherit
        // text-overflow, so containers don't.
        void ApplyInheritedStyle(Element& element, const ElementOptionsData& options, bool inheritOverflow = false);
    }

    inline ComponentMetrics GetComponentMetrics(ComponentSize size)
    {
        const DesignMetrics& m = c_sizeMetrics[(u32)size];
        return { Padding(Sp(m.V), Sp(m.H)), Sp(m.Gap) };
    }

    inline Padding ComponentPadding(ComponentSize size) { return GetComponentMetrics(size).Insets; }

    inline u16 ComponentGap(ComponentSize size) { return GetComponentMetrics(size).Gap; }

    struct CheckboxMetrics
    {
        u16 Box, Glyph;
    };

    struct CheckboxScale
    {
        f32 Box, Glyph;
    };

    inline constexpr CheckboxScale c_checkboxScaleEm[(u32)ComponentSize::Count] = {
        { 1.08f, 0.62f },
        { 1.23f, 0.74f },
        { 1.38f, 0.90f },
    };

    inline CheckboxMetrics GetCheckboxMetrics(ComponentSize size, u16 fontSize = 0)
    {
        const CheckboxScale& m = c_checkboxScaleEm[(u32)size];
        const f32 font = (f32)(fontSize > 0 ? fontSize : (u16)Theme::FontSize());
        return { (u16)(font * m.Box + 0.5f), (u16)(font * m.Glyph + 0.5f) };
    }

    inline u16 CornerRadiusForHeight(f32 heightPixels)
    {
        u16 base = Theme::ControlRadius();
        if (base == 0) return 0;

        f32 reference = (f32)Sp(DesignControlHeight(ComponentSize::Medium));
        if (reference <= 0.0f || heightPixels <= 0.0f) return base;

        u16 scaled = (u16)((f32)base * heightPixels / reference + 0.5f);
        return scaled > 0 ? scaled : 1;
    }

    inline u16 ControlCornerRadius(ComponentSize size) { return CornerRadiusForHeight((f32)Sp(DesignControlHeight(size))); }

    inline u16 ClampCornerRadius(u16 radius, f32 width, f32 height)
    {
        f32 limit = (width < height ? width : height) / 2.0f;
        if (limit <= 0.0f) return 0;
        return (f32)radius < limit ? radius : (u16)limit;
    }

    inline u16 SquareCornerRadius(f32 side) { return ClampCornerRadius(CornerRadiusForHeight(side), side, side); }

    inline Border ControlBorder() { return Border(c_controlBorderWidth); }

    inline Padding CollectionItemPadding() { return Padding(Sp(Theme::Spacing::XXS), Sp(Theme::Spacing::S)); }

    inline Padding CollectionRowPadding() { return Padding(0, CollectionItemPadding().Left); }

    inline u16 CollectionItemGap() { return Sp(Theme::Spacing::M); }

    inline constexpr u16 c_minSurfaceInsetDesign = 2;

    inline u16 CollectionSurfaceInset(ComponentSize size)
    {
        const u16 design = (u16)(c_sizeMetrics[(u32)size].V / 2);
        return Sp(design > c_minSurfaceInsetDesign ? design : c_minSurfaceInsetDesign);
    }

    inline f32 ComputeControlLineHeight() { return (f32)Renderer::MeasureInlineLineHeight(); }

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
        if (constraints.MinContent) return { (u32)metrics.LineBox.Width, (u32)metrics.LineBox.Height };
        return { LoopUI::Min((u32)metrics.LineBox.Width, constraints.MaxWidth), LoopUI::Min((u32)metrics.LineBox.Height, constraints.MaxHeight) };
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

    inline f32 ComputeControlHeightNoBorder(Padding padding) { return ComputeControlLineHeight() + (f32)padding.Top + (f32)padding.Bottom; }

    inline f32 ComputeControlHeightNoBorder(ComponentSize size) { return ComputeControlHeightNoBorder(GetComponentMetrics(size).Insets); }

    inline f32 ComputeControlHeightNoPadding() { return ComputeControlLineHeight() + (f32)c_controlBorderFrame; }

    inline f32 ComputeControlHeight(ComponentSize size)
    {
        Padding padding = GetComponentMetrics(size).Insets;
        return ComputeControlHeightNoPadding() + (f32)padding.Top + (f32)padding.Bottom;
    }

    inline Size ControlMinHeight(ComponentSize size, Border border = ControlBorder())
    {
        return SizePixels((u16)(ComputeControlHeightNoBorder(size) + (f32)(border.Top + border.Bottom) + 0.5f));
    }

    inline constexpr u16 DesignRowVerticalPadding(ComponentSize size) { return (u16)(c_sizeMetrics[(u32)size].V / 2); }

    inline u16 RowVerticalPadding(ComponentSize size) { return Sp(DesignRowVerticalPadding(size)); }

    inline u16 BadgeFontSize(ComponentSize size)
    {
        switch (size)
        {
        case ComponentSize::Small: return Em(Theme::Type::Caption);
        case ComponentSize::Large: return Em(Theme::Type::Body);
        default: return Em(Theme::Type::Compact);
        }
    }

    inline ElementOptions MergeElementOptions(const ElementOptionsData& caller, const ElementOptionsData& defaults)
    {
        return caller.WithDefaults(defaults);
    }

    inline TextOptions MergeTextOptions(const TextOptions& caller, const TextOptions& defaults)
    {
        TextOptions result(MergeElementOptions(caller, defaults));
        if (caller.Layout.AlignSelf && !caller.Layout.Width && result.Layout.Width.Or(SizeFit()).Kind == SizeKind::Fill) result.Layout.Width = SizeFit();
        return result;
    }

    inline bool OnlyText(const ElementOptionsData& o)
    {
        const ElementLayout& l = o.Layout;
        const ElementStyleOptions& s = o.Style;
        const ElementBehaviorOptions& b = o.Behavior;
        const bool layout = l.Margin || l.Padding || l.Border || l.Width || l.Height || l.MaxWidth || l.MaxHeight || l.MinWidth || l.MinHeight ||
                            l.RowGap || l.ColumnGap || l.Inset || l.FlexGrow || l.FlexShrink || l.Direction || l.JustifyContent || l.AlignItems ||
                            l.AlignSelf || l.AlignContent || l.Overflow || l.Position || l.Wrap || l.Reverse;
        const bool style = s.RenderBackground || s.RenderForeground || s.Cursor || s.Layer || s.MeasureContent || s.BackgroundColor || s.BorderColor ||
                           s.BorderRadius || s.Opacity || s.Material || s.Shadow;
        const bool behavior = b.Hoverable || b.Draggable || b.HideScrollbar || b.MouseClickable || b.DropKinds || b.KeyboardFocusable ||
                              b.KeyboardActivatable || b.ArrowNav || b.FocusScope || b.Disabled ||
                              b.Selected || b.SuppressHoverOverlay || b.SuppressPressedOverlay || b.SuppressKeyboardFocusRing || b.SkipTabOrder || b.CaptureTab ||
                              b.TouchAction;
        return !layout && !style && !behavior;
    }

    template <typename T> inline T MakeResult(const ElementResult& base, const Element* root)
    {
        S_FAIL_IF(!root || !root->Is<T>(), LOOPUI_S("Component result does not match its root type"));
        T result = {};
        static_cast<ElementResult&>(result) = base;
        return result;
    }

    template <typename T> inline T MakeResult(const ElementResult& base) { return MakeResult<T>(base, base.Box); }

    inline u16 SquareIconInset(u16 side, u16 iconWidth) { return side > iconWidth ? (u16)((side - iconWidth) / 2u) : (u16)0; }

    inline Padding SquareIconPadding(u16 iconWidth, u16 iconHeight, u16 pad)
    {
        const u16 maxDim = iconWidth > iconHeight ? iconWidth : iconHeight;
        const u16 side = (u16)(maxDim + 2u * pad);
        const u16 padLeft = SquareIconInset(side, iconWidth);
        const u16 padRight = (u16)(side - iconWidth - padLeft);
        const u16 padTop = SquareIconInset(side, iconHeight);
        const u16 padBottom = (u16)(side - iconHeight - padTop);
        return Padding(padTop, padRight, padBottom, padLeft);
    }

    inline Padding FitAffixPadding(u16 iconWidth, u16 iconHeight, u16 preferredPadV, u16 contentBox)
    {
        u16 occupied = (u16)(iconHeight + c_controlBorderFrame);
        u16 avail = contentBox > occupied ? (u16)((contentBox - occupied) / 2u) : (u16)0;
        u16 padV = preferredPadV < avail ? preferredPadV : avail;
        return SquareIconPadding(iconWidth, iconHeight, padV);
    }

    struct AffixFit
    {
        u16 FieldPadV;
        Padding Button;
    };

    inline AffixFit FitAffixButton(Icons::Icon icon, u16 fontSize, ComponentSize fieldSize, ComponentSize buttonSize)
    {
        const Renderer::InlineMetrics metrics = Renderer::MeasureIcon(icon, fontSize);
        const u16 controlHeight = (u16)(ComputeControlHeightNoBorder(fieldSize) + (f32)c_controlBorderFrame + 0.5f);
        const u16 button = (u16)(metrics.LineBox.Height + c_controlBorderFrame);
        const u16 room = controlHeight > button + c_controlBorderFrame ? (u16)(controlHeight - button - c_controlBorderFrame) : (u16)0;

        AffixFit fit = {};
        const u16 preferredPadV = Sp(Theme::Spacing::XXS);
        const u16 maxPadV = (u16)(room / 2u);
        fit.FieldPadV = preferredPadV < maxPadV ? preferredPadV : maxPadV;
        const u16 contentBox =
            controlHeight > c_controlBorderFrame + 2u * fit.FieldPadV ? (u16)(controlHeight - c_controlBorderFrame - 2u * fit.FieldPadV) : (u16)0;
        fit.Button = FitAffixPadding(metrics.Natural.Width, metrics.LineBox.Height, ComponentPadding(buttonSize).Top, contentBox);
        return fit;
    }

    namespace Chrome
    {
        enum class Edge : u8
        {
            None,
            Quiet,
            Control,
            Indicator,
        };

        inline Color EdgeColor(Edge edge)
        {
            switch (edge)
            {
            case Edge::Quiet: return Theme::GetColor(Theme::ColorToken::BorderSubtle);
            case Edge::Control: return Theme::GetColor(Theme::ColorToken::Border);
            case Edge::Indicator: return Theme::GetColor(Theme::ColorToken::ControlTrack);
            default: return {};
            }
        }

        inline Color ContentOn(Color fill)
        {
            return fill == Theme::GetColor(Theme::ColorToken::Accent) ? Theme::GetColor(Theme::ColorToken::AccentForeground) : Theme::TextOn(fill);
        }

        inline Color DividerColor() { return Theme::GetColor(Theme::ColorToken::BorderSubtle); }

        enum class Emphasis : u8
        {
            Neutral,
            Accent,
            Danger,
            Outline,
            Quiet,
        };

        struct Paint
        {
            Color Fill;
            Color Content;
            Color Outline;
        };

        inline Paint FillFor(Emphasis emphasis)
        {
            const Color text = Theme::GetColor(Theme::ColorToken::Text);
            switch (emphasis)
            {
            case Emphasis::Accent:
            {
                const Color fill = Theme::GetColor(Theme::ColorToken::Accent);
                return { fill, ContentOn(fill), EdgeColor(Edge::Control) };
            }
            case Emphasis::Danger:
            {
                const Color fill = Theme::GetColor(Theme::ColorToken::Danger);
                return { fill, ContentOn(fill), EdgeColor(Edge::Control) };
            }
            case Emphasis::Outline: return { {}, text, EdgeColor(Edge::Quiet) };
            case Emphasis::Quiet: return { {}, text, {} };
            default: return { Theme::GetColor(Theme::ColorToken::SurfaceControl), text, EdgeColor(Edge::Control) };
            }
        }

        inline Color ValidationColor(ValidationState status)
        {
            switch (status)
            {
            case ValidationState::Error: return Theme::GetColor(Theme::ColorToken::Danger);
            case ValidationState::Warning: return Theme::GetColor(Theme::ColorToken::Warning);
            case ValidationState::Success: return Theme::GetColor(Theme::ColorToken::Success);
            default: return {};
            }
        }

        inline const SChar* ValidationName(ValidationState status)
        {
            switch (status)
            {
            case ValidationState::Error: return LOOPUI_S("error");
            case ValidationState::Warning: return LOOPUI_S("warning");
            case ValidationState::Success: return LOOPUI_S("success");
            default: return LOOPUI_S("none");
            }
        }

        inline Color FieldSurface()
        {
            return Theme::GetColor(Theme::ColorToken::SurfaceControl);
        }

        inline ElementOptions FieldFrame(ComponentSize size, FieldStyle style, ValidationState status = ValidationState::None)
        {
            const ComponentMetrics metrics = GetComponentMetrics(size);
            ElementOptions frame = ElementOptions{}
                                       .Padding(metrics.Insets)
                                       .Gap(metrics.Gap)
                                       .Border(ControlBorder())
                                       .BorderRadius(BorderRadius(ControlCornerRadius(size)));
            if (style == FieldStyle::Outlined)
            {
                const Color border = status != ValidationState::None ? ValidationColor(status) : EdgeColor(Edge::Control);
                frame.BackgroundColor(FieldSurface()).BorderColor(border).BoxShadow(Theme::Shadow(Theme::Elevation::Control));
            }
            return frame;
        }

        inline Color FieldAffixColor() { return Theme::GetColor(Theme::ColorToken::TextSecondary); }

        enum class SurfaceRole : u8
        {
            Panel,
            Floating,
            Dialog,
        };

        inline ElementOptions Surface(SurfaceRole role)
        {
            ElementOptions surface = ElementOptions{}.Border(ControlBorder()).BorderColor(EdgeColor(Edge::Quiet));
            if (role == SurfaceRole::Panel)
            {
                return surface.BackgroundColor(Theme::GetColor(Theme::ColorToken::Surface)).BorderRadius(BorderRadius(Theme::PanelRadius()));
            }
            const u16 radius = role == SurfaceRole::Dialog ? Theme::SurfaceRadius() : Theme::PanelRadius();
            return surface.BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceRaised))
                .BorderRadius(BorderRadius(radius))
                .Frost()
                .BoxShadow(Theme::Shadow(Theme::Elevation::Floating));
        }

        inline void DrawStateOverlays(const Element* host, Rect32 rect, u16 radius, Color fill)
        {
            if (!host || !host->Behavior.Hoverable) return;
            const f32 hotT = host->State.SampleHotT();
            const f32 activeT = host->State.SampleActiveT();
            if (hotT <= 0.0f && activeT <= 0.0f) return;
            const Theme::Internal::ForegroundChrome chrome = Theme::Internal::ResolveForegroundChrome(fill, {});
            if (hotT > 0.0f) Renderer::FillRect(rect, chrome.HoverOverlay.ScaleAlpha(hotT), radius, radius, radius, radius);
            if (activeT > 0.0f) Renderer::FillRect(rect, chrome.PressedOverlay.ScaleAlpha(activeT), radius, radius, radius, radius);
        }

        enum class Status : u8
        {
            Info,
            Success,
            Warning,
            Danger,
        };

        inline Color StatusColor(Status status)
        {
            switch (status)
            {
            case Status::Success: return Theme::GetColor(Theme::ColorToken::Success);
            case Status::Warning: return Theme::GetColor(Theme::ColorToken::Warning);
            case Status::Danger: return Theme::GetColor(Theme::ColorToken::Danger);
            default: return Theme::GetColor(Theme::ColorToken::Info);
            }
        }

        inline Color StatusSubtleColor(Status status)
        {
            switch (status)
            {
            case Status::Success: return Theme::GetColor(Theme::ColorToken::SuccessSubtle);
            case Status::Warning: return Theme::GetColor(Theme::ColorToken::WarningSubtle);
            case Status::Danger: return Theme::GetColor(Theme::ColorToken::DangerSubtle);
            default: return Theme::GetColor(Theme::ColorToken::InfoSubtle);
            }
        }

        inline Paint FillFor(Status status)
        {
            const Color fill = StatusColor(status);
            return { fill, ContentOn(fill), EdgeColor(Edge::Control) };
        }

        inline Icons::Icon StatusIcon(Status status)
        {
            switch (status)
            {
            case Status::Success: return Icons::Id::Completed;
            case Status::Warning: return Icons::Id::Warning;
            case Status::Danger: return Icons::Id::Error;
            default: return Icons::Id::Info;
            }
        }
    }
}
