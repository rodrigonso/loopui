#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/platform/icons/icons.h"

namespace UI::Chrome
{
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

    inline Color ContentOn(Color fill)
    {
        return fill == Theme::GetColor(Theme::ColorToken::Accent) ? Theme::GetColor(Theme::ColorToken::AccentForeground) : Theme::TextOn(fill);
    }

    inline Color DividerColor() { return Theme::GetColor(Theme::ColorToken::Border); }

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

    inline void DrawStateOverlays(const Element* host, Rect32 rect, u16 radius)
    {
        if (!host || !host->Behavior.Hoverable) return;
        const f32 hotT = host->State.SampleHotT();
        if (hotT > 0.0f)
        {
            Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Hover).ScaleAlpha(hotT), radius, radius, radius, radius);
        }
        const f32 activeT = host->State.SampleActiveT();
        if (activeT > 0.0f)
        {
            Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Pressed).ScaleAlpha(activeT), radius, radius, radius,
                radius);
        }
    }

    inline void DrawFocusRing(Rect32 rect, BorderRadius radius, f32 t, i32 offset = 2)
    {
        if (t <= 0.0f) return;
        const Rect32 ring = { rect.Left - offset, rect.Top - offset, rect.Right + offset, rect.Bottom + offset };
        Renderer::DrawRect(ring, Theme::GetColor(Theme::ColorToken::FocusRing).ScaleAlpha(t), 2, (u16)(radius.TopLeft + offset),
            (u16)(radius.TopRight + offset), (u16)(radius.BottomRight + offset), (u16)(radius.BottomLeft + offset));
    }

    inline void DrawCheckBox(Rect32 rect, Border border, u16 radius, bool checked, Color checkedColor, Color uncheckedColor, u16 iconSize,
        AnimColor* bgAnim, AnimFloat* checkAnim, const Element* overlayHost = nullptr)
    {
        const Color bgColor = Animate(bgAnim, checked ? checkedColor : uncheckedColor, Motion::State);
        const Color borderColor = checked ? checkedColor : EdgeColor(Edge::Control);
        Renderer::DrawBorder(rect, bgColor, borderColor, border.Left, border.Top, border.Right, border.Bottom, radius, radius, radius, radius);
        if (overlayHost) DrawStateOverlays(overlayHost, rect, radius);

        const f32 checkOpacity = Animate(checkAnim, checked ? 1.0f : 0.0f, Motion::State);
        if (checkOpacity > 0.01f)
        {
            Renderer::DrawIcon(IconId::Checkmark, rect, ContentOn(checkedColor).ScaleAlpha(checkOpacity), iconSize);
        }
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
