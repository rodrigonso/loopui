#pragma once
#include "loopui/ui/settings.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/theme_internal.h"
#include "loopui/renderer/icons/icons.h"
#include "loopui/renderer/renderer.h"

namespace UI
{
    inline constexpr u16 c_controlBorderWidth = 1;
    inline constexpr u16 c_controlBorderFrame = 2 * c_controlBorderWidth;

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
        // Keep the frame out of the Tab order when a child owns keyboard input.
        inline ElementBehaviorOptions TakeFocusOptions(ElementBehaviorOptions& frame)
        {
            ElementBehaviorOptions target = {
                .KeyboardFocusable = frame.KeyboardFocusable,
                .KeyboardActivatable = frame.KeyboardActivatable,
                .SuppressKeyboardFocusRing = frame.SuppressKeyboardFocusRing,
                .SkipTabOrder = frame.SkipTabOrder,
                .CaptureTab = frame.CaptureTab,
            };
            frame.KeyboardFocusable = false;
            frame.KeyboardActivatable = false;
            frame.CaptureTab = false;
            return target;
        }

        // inheritOverflow also hands `options.Text.Overflow` down, for grid cells: CSS doesn't inherit
        // text-overflow, so containers don't.
        void ApplyInheritedStyle(Element& element, const ElementOptionsData& options, bool inheritOverflow = false);
    }

    inline Padding ComponentPadding(ComponentSize size)
    {
        const DesignMetrics& m = c_sizeMetrics[(u32)size];
        return Padding(Sp(m.V), Sp(m.H));
    }

    inline u16 ComponentGap(ComponentSize size) { return Sp(c_sizeMetrics[(u32)size].Gap); }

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

    inline Border ControlBorder() { return Border(c_controlBorderWidth); }

    inline u16 MeasureControlHeight(Padding padding, Border border)
    {
        const i32 height = Renderer::MeasureInlineLineHeight() + padding.Top + padding.Bottom + border.Top + border.Bottom;
        return (u16)LoopUI::Min(height, (i32)UINT16_MAX);
    }

    inline Padding CollectionItemPadding() { return Padding(Sp(Theme::Spacing::XXS), Sp(Theme::Spacing::S)); }

    inline u16 CollectionItemGap() { return Sp(Theme::Spacing::M); }

    inline constexpr u16 DesignRowVerticalPadding(ComponentSize size) { return (u16)(c_sizeMetrics[(u32)size].V / 2); }

    inline u16 RowVerticalPadding(ComponentSize size) { return Sp(DesignRowVerticalPadding(size)); }

    inline u16 CollectionSurfaceInset(ComponentSize size)
    {
        return Sp(LoopUI::Max(DesignRowVerticalPadding(size), Theme::Spacing::XXS));
    }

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

    inline u16 BadgeFontSize(ComponentSize size)
    {
        switch (size)
        {
        case ComponentSize::Small: return Em(Theme::Type::Caption);
        case ComponentSize::Large: return Em(Theme::Type::Body);
        default: return Em(Theme::Type::Compact);
        }
    }

    inline TextOptions MergeTextOptions(const TextOptions& caller, const TextOptions& defaults)
    {
        // Apply box defaults to the base only; constructing from ElementOptions would lose selection.
        TextOptions result = caller;
        static_cast<ElementOptionsData&>(result) = caller.WithDefaults(defaults);
        if (caller.Layout.AlignSelf && !caller.Layout.Width && result.Layout.Width.Or(SizeFit()).Kind == SizeKind::Fill) result.Layout.Width = SizeFit();
        return result;
    }

    // A label inherits its owner's text, not its box or interaction options. Inline labels
    // use the same resolution as child Text elements without copying the whole options object.
    inline ElementText ResolveLabelText(const ElementText& owner, const TextOptions& label, Color fallbackColor, u16 fallbackSize)
    {
        ElementText text = label.Text.WithDefaults(owner);
        text.Wrapping = text.Wrapping.Or(TextWrap::NoWrap);
        text.FontColor = text.FontColor.Or(fallbackColor);
        text.FontSize = text.FontSize.Or(fallbackSize);
        return text;
    }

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
        const u16 innerHeight = MeasureControlHeight(ComponentPadding(fieldSize), Border(0));
        const u16 button = (u16)(metrics.LineBox.Height + c_controlBorderFrame);
        const u16 room = innerHeight > button ? (u16)(innerHeight - button) : 0;
        const u16 pad = LoopUI::Min(Sp(Theme::Spacing::XXS), (u16)(room / 2));
        return { pad, FitAffixPadding(metrics.Natural.Width, metrics.LineBox.Height, ComponentPadding(buttonSize).Top, innerHeight - 2 * pad) };
    }

    namespace Chrome
    {
        u16 CornerClearance(u16 radius, u32 depth);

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

        inline Color DividerColor() { return Theme::GetColor(Theme::ColorToken::BorderSubtle); }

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

        inline Color FieldAffixColor() { return Theme::GetColor(Theme::ColorToken::TextSecondary); }

        ElementOptions CompactControl(ComponentSize size);

        inline Padding ChipFieldPadding(ComponentSize size, u16 contentHeight)
        {
            const Padding padding = ComponentPadding(size);
            const u16 innerHeight = MeasureControlHeight(padding, Border(0));
            const u16 inset = innerHeight > contentHeight ? (u16)((innerHeight - contentHeight) / 2) : 0;
            return Padding(inset, padding.Right, inset, inset);
        }

        inline u16 LargestCorner(Corners c)
        {
            return LoopUI::Max(LoopUI::Max(c.TopLeft, c.TopRight), LoopUI::Max(c.BottomLeft, c.BottomRight));
        }

        inline void DrawStateOverlays(Rect32 rect, Corners corners, Color fill, f32 hotT, f32 activeT)
        {
            if (hotT <= 0.0f && activeT <= 0.0f) return;
            const Theme::Internal::StateOverlays overlays = Theme::Internal::ResolveStateOverlays(fill);
            if (hotT > 0.0f) Renderer::FillRect(rect, overlays.Hover.ScaleAlpha(hotT), corners.TopLeft, corners.TopRight, corners.BottomRight, corners.BottomLeft);
            if (activeT > 0.0f) Renderer::FillRect(rect, overlays.Pressed.ScaleAlpha(activeT), corners.TopLeft, corners.TopRight, corners.BottomRight, corners.BottomLeft);
        }

        inline void DrawStateOverlays(const Element* host, Rect32 rect, u16 radius, Color fill)
        {
            if (!host || !host->Behavior.Hoverable) return;
            DrawStateOverlays(rect, Corners(radius), fill, host->State.SampleHotT(), host->State.SampleActiveT());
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
