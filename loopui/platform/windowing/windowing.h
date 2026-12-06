#pragma once
#include "loopui/core/types/basictypes.h"

namespace Windowing
{
    struct Handle
    {
        void* Value = nullptr;

        bool IsValid() const { return Value != nullptr; }
        bool operator==(const Handle& other) const { return Value == other.Value; }
        bool operator!=(const Handle& other) const { return Value != other.Value; }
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
