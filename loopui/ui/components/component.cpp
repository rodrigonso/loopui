#include "loopui/pch.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/internal/component.h"
#include <cmath>
#include <numbers>

namespace UI
{
    ComponentSize EffectiveComponentSize(Opt<ComponentSize> size)
    {
        if (size) return *size;
        return GetInheritedStyle().Size.Or(Settings::GetDefaultComponentSize());
    }

    ControlMetrics GetControlMetrics(Opt<ComponentSize> size)
    {
        const ComponentSize resolved = EffectiveComponentSize(size);
        const Padding padding = ComponentPadding(resolved);
        return { padding, ComponentGap(resolved), ControlMinHeight(resolved), ControlCornerRadius(resolved), c_controlBorderWidth };
    }

    Size ControlMinHeight(Opt<ComponentSize> size, Opt<Border> border)
    {
        return SizePhysical(MeasureControlHeight(ComponentPadding(EffectiveComponentSize(size)), border.Or(ControlBorder())));
    }

    u16 ClampCornerRadius(u16 radius, f32 width, f32 height)
    {
        const f32 limit = ceilf(max(0.0f, min(width, height) * 0.5f));
        return (u16)min((f32)radius, limit);
    }

    u16 CornerRadiusForHeight(f32 height)
    {
        const u16 base = Theme::ControlRadius();
        if (!base || height <= 0.0f) return 0;
        const f32 reference = (f32)Sp(DesignControlHeight(ComponentSize::Medium));
        const f32 scaled = base * height / reference;
        return (u16)min(min(ceilf(height * 0.5f), (f32)UINT16_MAX), max(1.0f, scaled + 0.5f));
    }

    u16 CornerRadiusForHeight(Size height) { return CornerRadiusForHeight(ToLogical(height)); }

    u16 CapsuleCornerRadius(i32 thickness)
    {
        if (thickness <= 0) return 0;
        const f32 radius = (thickness / 2) * min(Theme::Internal::Roundness(), 1.0f);
        return (u16)min(radius + 0.5f, (f32)UINT16_MAX);
    }

    u16 ControlCornerRadius(Opt<ComponentSize> size)
    {
        return CornerRadiusForHeight(ControlMinHeight(size));
    }

    u16 PanelCornerRadius(Opt<ComponentSize> size)
    {
        const ComponentSize resolved = EffectiveComponentSize(size);
        const u16 limit = (u16)ceilf(ToLogical(ControlMinHeight(resolved)) * 0.5f) + CollectionSurfaceInset(resolved) + c_controlBorderWidth;
        return min(Theme::PanelRadius(), limit);
    }

    namespace Chrome
    {
        Color ContentOn(Color fill)
        {
            return fill == Theme::GetColor(Theme::ColorToken::Accent) ? Theme::GetColor(Theme::ColorToken::AccentForeground) : Theme::TextOn(fill);
        }

        Paint FillFor(Emphasis emphasis)
        {
            const Color text = Theme::GetColor(Theme::ColorToken::Text);
            switch (emphasis)
            {
            case Emphasis::Accent:
            case Emphasis::Danger:
            {
                const Color fill = Theme::GetColor(emphasis == Emphasis::Accent ? Theme::ColorToken::Accent : Theme::ColorToken::Danger);
                return { fill, ContentOn(fill), EdgeColor(Edge::Control) };
            }
            case Emphasis::Outline: return { {}, text, EdgeColor(Edge::Quiet) };
            case Emphasis::Quiet: return { {}, text, {} };
            default: return { FieldSurface(), text, EdgeColor(Edge::Control) };
            }
        }

        Color ValidationColor(ValidationState status)
        {
            switch (status)
            {
            case ValidationState::Error: return Theme::GetColor(Theme::ColorToken::Danger);
            case ValidationState::Warning: return Theme::GetColor(Theme::ColorToken::Warning);
            case ValidationState::Success: return Theme::GetColor(Theme::ColorToken::Success);
            default: return {};
            }
        }

        ElementOptions Control(Opt<ComponentSize> size, const ElementLayout& layout)
        {
            const ControlMetrics metrics = GetControlMetrics(size);
            ElementOptions control = {};
            control._Size = size;
            control.Height(SizeFit()).Padding(metrics.Padding).Gap(metrics.Gap).BorderRadius(metrics.CornerRadius);
            if (!layout.Height && !layout.MinHeight)
                control.MinHeight(layout.Border ? ControlMinHeight(size, layout.Border) : metrics.Height);
            return control;
        }

        ElementOptions CompactControl(ComponentSize size)
        {
            ElementOptions control = Control(size);
            control.Layout.MinHeight = {};
            control.Layout.Padding->Top = control.Layout.Padding->Bottom = RowVerticalPadding(size);
            control.Width(SizeFit()).Row().Border(ControlBorder()).FontSize(BadgeFontSize(size))
                .JustifyContent(JustifyContent::Center).AlignItems(AlignItems::Center);
            return control;
        }

        ElementOptions FieldFrame(Opt<ComponentSize> size, FieldStyle style, ValidationState status, const ElementLayout& layout)
        {
            ElementOptions frame = Control(size, layout);
            frame.Border(ControlBorder());
            if (style == FieldStyle::Outlined)
            {
                const Color border = status == ValidationState::None ? EdgeColor(Edge::Control) : ValidationColor(status);
                frame.BackgroundColor(FieldSurface()).BorderColor(border).BoxShadow(Theme::Shadow(Theme::Elevation::Control));
            }
            return frame;
        }

        ElementOptions Panel(Opt<ComponentSize> size)
        {
            ElementOptions panel = {};
            panel._Size = size;
            return panel.Border(ControlBorder()).BorderColor(EdgeColor(Edge::Quiet))
                .BorderRadius(PanelCornerRadius(size)).BackgroundColor(Theme::GetColor(Theme::ColorToken::Surface));
        }

        Logical::Corners InnerCorners(const ElementOptionsData& surface)
        {
            return Internal::InsetCorners(surface.Style.BorderRadius.Or(BorderRadius{}), surface.Layout.Border.Or(Border{}));
        }

        u16 ContentRadius(const Element& surface)
        {
            return (u16)(ToLogical(LargestCorner(Internal::InsetCorners(InnerClipRadii(&surface), surface.Layout.Padding))) + 0.5f);
        }

        static f32 CornerInset(u16 radius) { return radius * (1.0f - std::numbers::sqrt2_v<f32> / 2); }

        u16 CornerClearance(u16 radius, u32 depth)
        {
            if (depth >= radius) return 0;
            return (u16)ceilf(radius - sqrtf(depth * (2.0f * radius - depth)));
        }

        Padding RowPadding(Logical::Corners corners, Size height, u16 vertical)
        {
            const f32 extent = ToLogical(height);
            const u16 base = CollectionItemPadding().Left;
            auto side = [&](u16 a, u16 b) {
                const u16 radius = ClampCornerRadius(max(a, b), extent, extent);
                return (u16)(base + CornerInset(radius) + 0.5f);
            };
            return { vertical, side(corners.TopRight, corners.BottomRight), vertical, side(corners.TopLeft, corners.BottomLeft) };
        }

        Padding SafePadding(Logical::Corners corners, Padding base)
        {
            auto edge = [](u16 a, u16 b, u16 pad) { return max(pad, (u16)ceilf(CornerInset(max(a, b)))); };
            return { edge(corners.TopLeft, corners.TopRight, base.Top), edge(corners.TopRight, corners.BottomRight, base.Right),
                edge(corners.BottomLeft, corners.BottomRight, base.Bottom), edge(corners.TopLeft, corners.BottomLeft, base.Left) };
        }

        void RowRegion::FitRows(Size minHeight)
        {
            if (!MinInset || !Radius || !*Radius) return;
            const u16 limit = ClampCornerRadius(*Radius, (f32)MaxWidth, ToLogical(minHeight));
            if (limit == *Radius) return;

            const u16 outer = *Radius + Insets.Left;
            const u16 inset = MinInset + (u16)ceilf(CornerInset(outer - MinInset - limit));
            if (inset <= Insets.Left) return;
            MaxWidth = (u16)max(1, MaxWidth - 2 * (inset - Insets.Left));
            Insets = Padding(inset);
            Radius = outer - inset;
        }

        u16 RowRegion::RowRadius(Size height) const
        {
            return ClampCornerRadius(Radius ? *Radius : CornerRadiusForHeight(height), (f32)MaxWidth, ToLogical(height));
        }

        RowRegion InsetRegion(const ElementOptionsData& surface, Opt<Size> maxWidth, Opt<Size> maxHeight, Opt<Size> contentHeight)
        {
            const auto extent = [](Opt<Size> size) -> i32 {
                const bool fixed = size && (size->Kind == SizeKind::Pixels || size->Kind == SizeKind::PhysicalPixels);
                return fixed ? (i32)ToLogical(*size) : UINT16_MAX;
            };
            const auto& layout = surface.Layout;
            const Border border = layout.Border.Or(Border{});
            const auto& padding = layout.Padding;
            const i32 width = min(extent(maxWidth), min(extent(layout.Width), extent(layout.MaxWidth))) - border.Left - border.Right;
            i32 height = min(extent(maxHeight), min(extent(layout.Height), extent(layout.MaxHeight))) - border.Top - border.Bottom;
            if (contentHeight)
            {
                const i32 content = min(extent(contentHeight), (i32)UINT16_MAX);
                const i32 fit = padding ? content + padding->Top + padding->Bottom : (i32)(content * std::numbers::sqrt2_v<f32>);
                height = min(height, fit);
            }
            const Logical::Corners corners = InnerCorners(surface);
            const u16 limit = (u16)(max(0, min(width, height)) / 2);
            const Logical::Corners clamped = { min(corners.TopLeft, limit), min(corners.TopRight, limit),
                min(corners.BottomRight, limit), min(corners.BottomLeft, limit) };
            RowRegion region = {};
            if (padding) region.Insets = *padding;
            else
            {
                region.MinInset = CollectionSurfaceInset(EffectiveComponentSize(surface._Size));
                region.Insets = Padding(region.MinInset);
            }
            if (surface.Style.BorderRadius) region.Radius = LargestCorner(Internal::InsetCorners(clamped, region.Insets));
            region.MaxWidth = (u16)max(1, width - region.Insets.Left - region.Insets.Right);
            if (!padding) region.FitRows(ControlMinHeight(surface._Size));
            return region;
        }
    }
}
