#include "loopui/pch.h"
#include "harness/cli/view/preview.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/image.h"

namespace Harness::Cli::ViewApp
{
    f32 Preview::FitZoom(Size32 frame, Size32 available)
    {
        const f32 dpi = UI::GetEnvironment().Scale;
        const f32 width = floorf((f32)available.Width * dpi);
        const f32 height = floorf((f32)available.Height * dpi);
        return min(width / (f32)frame.Width, height / (f32)frame.Height);
    }

    Preview::Preview(Size32 frame, f32 zoom)
    {
        const f32 dpi = UI::GetEnvironment().Scale;
        auto scaled = [zoom](u32 pixels) { return max(1u, (u32)roundf((f32)pixels * zoom)); };
        auto boxSize = [dpi](u32 pixels)
        {
            const u32 content = max(1u, (u32)roundf((f32)pixels / dpi));
            return (u16)min(content + 2u, (u32)UINT16_MAX);
        };
        Pixels = { scaled(frame.Width), scaled(frame.Height) };
        BoxWidth = boxSize(Pixels.Width);
        BoxHeight = boxSize(Pixels.Height);

        const u32 multiple = Pixels.Width / frame.Width;
        const bool integerZoom = Pixels.Width == frame.Width * multiple && Pixels.Height == frame.Height * multiple;
        Sampling = integerZoom ? Image::Sampling::Nearest : Image::Sampling::Linear;

#if S_PLATFORM_MACOS
        constexpr u16 baseRadius = 10;
#else
        constexpr u16 baseRadius = 8;
#endif
        const u32 radius = UI::Theme::PanelRadius() ? (u32)roundf((f32)UI::Sp(baseRadius) * max(1.0f, zoom / dpi)) : 0u;
        Radius = (u16)min(radius, min(BoxWidth, BoxHeight) / 4u);
    }

    void Preview::Build(Image::Handle image, Color border, Point32 origin, f32 centerX, f32 centerY) const
    {
        const f32 dpi = UI::GetEnvironment().Scale;
        struct Axis
        {
            i16 Inset;
            f32 Translation;
            f32 Scale;
        };
        auto align = [dpi](i32 start, f32 center, u32 pixels, u16 boxSize) -> Axis
        {
            const f32 half = (f32)pixels * 0.5f;
            const f32 snappedCenter = (roundf(center * dpi - half) + half) / dpi;
            const f32 offset = snappedCenter - (f32)start - (f32)boxSize * 0.5f;
            const i16 inset = (i16)max(INT16_MIN + 1, min(INT16_MAX, (i32)roundf(offset)));
            return { inset, offset - (f32)inset, (f32)pixels / (dpi * (f32)(boxSize - 2)) };
        };
        const Axis x = align(origin.X, centerX, Pixels.Width, BoxWidth);
        const Axis y = align(origin.Y, centerY, Pixels.Height, BoxHeight);

        const u16 innerRadius = Radius > 1u ? (u16)(Radius - 1u) : (u16)0;
        UI::Element& box = UI::BeginContainer(S("frame_box"), UI::ElementOptions{}
            .Position(UI::Position::Absolute)
            .Inset(UI::Inset(y.Inset, UI::InsetAuto, UI::InsetAuto, x.Inset))
            .Width(UI::SizePixels(BoxWidth))
            .Height(UI::SizePixels(BoxHeight))
            .FlexShrink(0)
            .Border(UI::Border(1))
            .BorderColor(border)
            .BorderRadius(UI::BorderRadius(Radius))
            .Overflow(UI::Overflow::Hidden)
            .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Floating)));
        {
            box.VisualTransform = { x.Translation, y.Translation, x.Scale, y.Scale };
            UI::Image(S("live_frame"), image, UI::ImageOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizeFill())
                .Fit(UI::ImageFit::Fill)
                .BorderRadius(UI::BorderRadius(innerRadius))
                .Sampling(Sampling));
        }
        UI::EndContainer();
    }
}
