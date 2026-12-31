#include "loopui/pch.h"
#include "harness/cli/view/preview.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/image.h"

namespace Harness::Cli::ViewApp
{
    f32 Preview::FitZoom(Physical::Size frame, Physical::Size available)
    {
        return min((f32)available.Width / (f32)frame.Width, (f32)available.Height / (f32)frame.Height);
    }

    Preview::Preview(Physical::Size frame, f32 zoom)
    {
        auto scaled = [zoom](u32 pixels) { return max(1u, (u32)roundf((f32)pixels * zoom)); };
        const Physical::Size pixels = { scaled(frame.Width), scaled(frame.Height) };
        const u32 borders = 2u * UI::ToPhysical(1u);
        Box = { pixels.Width + borders, pixels.Height + borders };

        const u32 multiple = pixels.Width / frame.Width;
        const bool integerZoom = pixels.Width == frame.Width * multiple && pixels.Height == frame.Height * multiple;
        Sampling = integerZoom ? Image::Sampling::Nearest : Image::Sampling::Linear;

#if S_PLATFORM_MACOS
        constexpr u16 baseRadius = 10;
#else
        constexpr u16 baseRadius = 8;
#endif
        const u32 radius = (u32)roundf(UI::Theme::CornerRadius(baseRadius) * max(UI::ToPhysical(1.0f), zoom));
        Radius = (u16)min(radius, min(Box.Width, Box.Height) / 4u);
    }

    void Preview::Build(Image::Handle image, Color border, Physical::Point origin, f32 centerX, f32 centerY) const
    {
        auto inset = [](f32 center, u32 size, i32 start) { return (i32)roundf(center - (f32)size * 0.5f) - start; };
        UI::Element& box = UI::BeginContainer(S("frame_box"), UI::ElementOptions{}
            .Position(UI::Position::Absolute)
            .Width(UI::SizePhysical(Box.Width))
            .Height(UI::SizePhysical(Box.Height))
            .FlexShrink(0)
            .Border(UI::Border(1))
            .BorderColor(border)
            .Overflow(UI::Overflow::Hidden)
            .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Floating)));
        box.Layout.Inset = Physical::Inset(inset(centerY, Box.Height, origin.Y), UI::InsetAuto, UI::InsetAuto,
            inset(centerX, Box.Width, origin.X));
        box.Style.BorderRadius = Radius;
        UI::Image(S("live_frame"), image, UI::ImageOptions{}
            .Width(UI::SizeFill())
            .Height(UI::SizeFill())
            .Fit(UI::ImageFit::Fill)
            .Sampling(Sampling));
        UI::EndContainer();
    }
}
