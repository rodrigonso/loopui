#pragma once
#include "loopui/core/types/basictypes.h"

namespace Renderer
{
    enum class AlphaMode : u8 { Opaque, Premultiplied };

    struct FrameBackground
    {
        Color Clear = {};
        AlphaMode Alpha = AlphaMode::Opaque;
    };

    namespace Internal
    {
        struct OpaqueFillRange
        {
            OpaqueFillRange* Parent;
            u32 Start;
            u32 Count;
        };
    }
}
