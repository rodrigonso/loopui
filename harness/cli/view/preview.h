#pragma once
#include "loopui/renderer/image.h"

namespace Harness::Cli::ViewApp
{
    struct Preview
    {
        static f32 FitZoom(Physical::Size frame, Physical::Size available);
        Preview(Physical::Size frame, f32 zoom);
        void Build(Image::Handle image, Color border, Physical::Point origin, f32 centerX, f32 centerY) const;

        Physical::Size Box;

    private:
        Image::Sampling Sampling;
        u16 Radius;
    };
}
