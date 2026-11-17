#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/windowing/windowing.h"

struct SArena;

// What app and UI code ask of the context they run in. Every call here acts on the current
// context and belongs to the thread that drives it.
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

    // Asks the host to stop driving the context. The host finishes the frame in progress,
    // then shuts the app down.
    void RequestShutdown();

    // What the host reports about the surface the context draws to, refreshed every frame.
    struct Environment
    {
        Size32 Viewport = {}; // physical pixels
        f32 Scale = 1.0f;
        Windowing::AppBarMetrics AppBar = {};
        u32 DoubleClickTimeMs = 500;
        bool SystemDark = true;
        // The platform asks apps to keep motion to a minimum.
        bool ReducedMotion = false;
        bool Maximized = false;
    };

    const Environment& GetEnvironment();

    enum class WindowCommand : u8
    {
        Minimize,
        ToggleMaximize,
        Close,
    };

    // Asks the host to act on its window. A host without one ignores it.
    void RequestWindowCommand(WindowCommand command);

    // The clipboard as the host provides it: the system's under a window host, a private one
    // under an offscreen host, so automation never reads or overwrites the user's.
    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }
}
