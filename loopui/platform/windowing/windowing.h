#pragma once
#include "loopui/core/types/basictypes.h"

namespace Windowing
{
    enum class Backdrop : u8
    {
        Solid,
        Subtle,
        Layered,
        Frosted,
        Count,
    };

    enum class Cursor : u8
    {
        Arrow = 0,
        IBeam,
        Hand,
        SizeNS,
        SizeWE,
        SizeNWSE,
        SizeNESW,
        SizeAll,
        Wait,
        NotAllowed,
        Count,
    };

    struct AppBarMetrics
    {
        u16 LeadingControlInset = 0;
        u16 TrailingControlInset = 0;
        u16 MinimumHeight = 0;
        bool ControlsAreNative = false;
    };
}
