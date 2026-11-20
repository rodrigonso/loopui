#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/platform/icons/icons.h"

// The few ways a component paints itself. A component takes its fills, edges, field frames and
// surfaces from here instead of choosing tokens one at a time, so two components that mean the
// same thing look the same. docs/design.md states the rules these encode.
//
// Focus, hover and press are not chosen here because no component chooses them: the framework
// paints the focus ring (for keyboard focus only) and the hover and press overlays over every
// interactive element. A component that draws a part of itself by hand draws them over that part
// with DrawStateOverlays and DrawFocusRing.
namespace UI::Chrome
{
    // Both surface and control edges use the same subtle outline.
    enum class Edge : u8
    {
        None,
        Quiet,
        Control,
    };

    inline Color EdgeColor(Edge edge)
    {
        switch (edge)
        {
        case Edge::Quiet:
        case Edge::Control: return Theme::GetColor(Theme::ColorToken::BorderSubtle);
        default: return {};
        }
    }

    // Text and glyphs on a fill: the accent's tuned foreground on the accent, and whichever of
    // black or white reads on anything else.
    inline Color ContentOn(Color fill)
    {
        return fill == Theme::GetColor(Theme::ColorToken::Accent) ? Theme::GetColor(Theme::ColorToken::AccentForeground) : Theme::TextOn(fill);
    }

    // A hairline between regions or rows.
    inline Color DividerColor() { return Theme::GetColor(Theme::ColorToken::Border); }

    // How hard a filled control asks for attention. Accent spends the view's one accent; Danger is
    // for what destroys; Quiet has no fill or edge until the pointer reaches it.
    enum class Emphasis : u8
    {
        Neutral,
        Accent,
        Danger,
        Outline,
        Quiet,
    };

    // A filled control's fill, the colour of the label and icons on it, and its edge.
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
            return { fill, ContentOn(fill), {} };
        }
        case Emphasis::Danger:
        {
            const Color fill = Theme::GetColor(Theme::ColorToken::Danger);
            return { fill, ContentOn(fill), {} };
        }
        case Emphasis::Outline: return { {}, text, EdgeColor(Edge::Quiet) };
        case Emphasis::Quiet: return { {}, text, {} };
        default: return { Theme::GetColor(Theme::ColorToken::SurfaceMuted), text, EdgeColor(Edge::Quiet) };
        }
    }

    // The frame every text field, editor and picker trigger shares: a muted fill inside a control
    // edge, or neither. Bare keeps the border's width, so switching style never moves the content.
    inline ElementOptions FieldFrame(ComponentSize size, FieldStyle style)
    {
        const ComponentMetrics metrics = GetComponentMetrics(size);
        ElementOptions frame = ElementOptions{}
                                   .Padding(metrics.Insets)
                                   .Gap(metrics.Gap)
                                   .Border(ControlBorder())
                                   .BorderRadius(BorderRadius(ControlCornerRadius(size)));
        if (style == FieldStyle::Outlined)
        {
            frame.BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceMuted)).BorderColor(EdgeColor(Edge::Control));
        }
        return frame;
    }

    // Glyphs inside a field: a search icon, a chevron.
    inline Color FieldAffixColor() { return Theme::GetColor(Theme::ColorToken::TextSecondary); }

    enum class SurfaceRole : u8
    {
        Panel,    // content resting on the window: lists, cards. An edge and no shadow.
        Floating, // flyouts, menus and popovers
        Dialog,   // modals
    };

    // A surface's fill, edge, radius and elevation. Floating layers are raised, cast the floating
    // shadow and frost when frosted layers are on.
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

    // The hover and press overlays the framework draws over host's box, drawn over a part of it
    // instead: a checkbox's box, a switch's track. The host suppresses its own.
    inline void DrawStateOverlays(const Element* host, Rect32 rect, u16 radius)
    {
        if (!host || !host->Behavior.Hoverable) return;
        if (host->State.HotT > 0.0f)
        {
            Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Hover).ScaleAlpha(host->State.HotT), radius, radius, radius, radius);
        }
        if (host->State.ActiveT > 0.0f)
        {
            Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Pressed).ScaleAlpha(host->State.ActiveT), radius, radius, radius,
                radius);
        }
    }

    // The keyboard focus ring, offset outside rect and t of the way in. Its corners are offset
    // rounder than radius, so the gap round rect stays even. The framework draws it round every
    // focused element; a component draws it round the part the keys act on: a thumb, a day.
    inline void DrawFocusRing(Rect32 rect, BorderRadius radius, f32 t, i32 offset = 2)
    {
        if (t <= 0.0f) return;
        const Rect32 ring = { rect.Left - offset, rect.Top - offset, rect.Right + offset, rect.Bottom + offset };
        Renderer::DrawRect(ring, Theme::GetColor(Theme::ColorToken::FocusRing).ScaleAlpha(t), 2, (u16)(radius.TopLeft + offset),
            (u16)(radius.TopRight + offset), (u16)(radius.BottomRight + offset), (u16)(radius.BottomLeft + offset));
    }

    // What a message says about how things went. Alerts and toasts take their colour and icon from
    // here, so a warning reads the same in either.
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
