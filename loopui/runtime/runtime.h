#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/windowing/windowing.h"

struct SArena;

namespace Runtime
{
    namespace FrameReason
    {
        enum : u32
        {
            Input = 1 << 0,
            Animation = 1 << 1,
            Layout = 1 << 2,
            Window = 1 << 3,
        };
    }

    void RequestNextFrame(u32 reason);
    void RequestFrameAfter(u64 delayUs);

    u64 GetFrameTimeUs();
    f32 GetFrameDeltaMs();

    void RequestShutdown();

    struct Environment
    {
        Size32 Viewport = {};
        f32 Scale = 1.0f;
        Windowing::AppBarMetrics AppBar = {};
        u32 DoubleClickTimeMs = 500;
        bool SystemDark = true;
        bool ReducedMotion = false;
        bool Maximized = false;
        // The harness drives the app, offscreen: leave the desktop alone (don't open links, read the
        // system clipboard or register hotkeys).
        bool Automated = false;
    };

    const Environment& GetEnvironment();
    inline bool IsAutomated() { return GetEnvironment().Automated; }

    enum class WindowCommand : u8
    {
        Minimize,
        ToggleMaximize,
        Close,
    };

    void RequestWindowCommand(WindowCommand command);

    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }
}
