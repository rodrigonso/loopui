#pragma once
#include "loopui/platform/image/image.h"

namespace Harness::Cli::ViewApp
{
    struct Preview
    {
        static f32 FitZoom(Size32 frame, Size32 available);
        Preview(Size32 frame, f32 zoom);
        void Build(Image::Handle image, Color border, Point32 origin, f32 centerX, f32 centerY) const;

        u16 BoxWidth;
        u16 BoxHeight;

    private:
        Size32 Pixels;
        Image::Sampling Sampling;
        u16 Radius;
    };
}
