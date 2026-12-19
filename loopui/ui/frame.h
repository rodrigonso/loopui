#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/windowing/windowing.h"

struct SArena;

namespace UI
{
    using WindowMaterial = Windowing::Backdrop;
    enum class SurfaceMaterial : u8 { Solid, Frost, Glass, Count };

    struct ElementID
    {
        u64 Value = 0;

        constexpr ElementID() = default;
        constexpr explicit ElementID(u64 value) : Value(value) {}
        constexpr bool IsValid() const { return Value != 0; }
        constexpr explicit operator bool() const { return Value != 0; }
        constexpr bool operator==(ElementID other) const { return Value == other.Value; }
        constexpr bool operator!=(ElementID other) const { return Value != other.Value; }
    };
    static_assert(sizeof(ElementID) == 8);

    namespace FrameReason
    {
        enum : u32
        {
            Input = 1 << 0,
            Animation = 1 << 1,
            Layout = 1 << 2,
            Window = 1 << 3,
            Decorative = 1 << 4,
        };
    }

    struct Environment
    {
        Size32 Viewport = {};
        f32 Scale = 1.0f;
        Windowing::AppBarMetrics AppBar = {};
        // Material active for this frame. Offscreen and unsupported windows use Solid.
        UI::WindowMaterial WindowMaterial = UI::WindowMaterial::Solid;
        u32 DoubleClickTimeMs = 500;
        bool SystemDark = true;
        bool ReducedMotion = false;
        bool Maximized = false;
        // The harness drives the app, offscreen: leave the desktop alone (don't open links, read the
        // system clipboard or register hotkeys).
        bool Automated = false;
        Size32 DragThreshold = { 4, 4 }; // Logical distance from the press, per axis.
    };

    enum class WindowCommand : u8
    {
        Minimize,
        ToggleMaximize,
        Close,
    };

    void RequestNextFrame(u32 reason);
    void RequestFrameAfter(u64 delayUs);
    u64 GetFrameTimeUs();
    f32 GetFrameDeltaMs();
    const Environment& GetEnvironment();
    inline bool IsAutomated() { return GetEnvironment().Automated; }
    void RequestWindowCommand(WindowCommand command);
}
