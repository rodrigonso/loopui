#pragma once
#include "loopui/core/types/basictypes.h"

namespace Renderer
{
    struct ShaderSurface;
    enum class AlphaMode : u8 { Opaque, Premultiplied };

    struct FrameBackground
    {
        Color Clear = {};
        AlphaMode Alpha = AlphaMode::Opaque;
    };

    namespace Internal
    {
        struct BackdropScope
        {
            ShaderSurface* Source = nullptr;
            f32 Threshold = 0;
            bool Invert = false;
            struct Ink
            {
                Color Normal;
                Color Alternate;
            };
            Ink Colors[3] = {};
        };

        struct OpaqueFillRange
        {
            OpaqueFillRange* Parent;
            u32 Start;
            u32 Count;
        };
    }
}
