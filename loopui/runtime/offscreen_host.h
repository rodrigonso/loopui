#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/context.h"

// A context with no window. Frames are drawn to an offscreen texture, the clock moves only when
// the caller steps it, and input arrives only through the context's queue. Nothing depends on
// the machine's display, input devices, clipboard or timing, so a run is reproducible: tests and
// automation drive apps through it.
//
// The window commands an app bar sends are kept here rather than acted on: closing requests
// shutdown and maximizing flips the environment's Maximized flag.
//
// Needs a process initialized with graphics. The thread that creates a host drives it.
namespace Runtime::Offscreen
{
    struct Host;

    struct HostDesc
    {
        const Config* App = nullptr;
        // Null when nothing persists.
        const SChar* AppDataDirectory = nullptr;
        Size32 Size = { 1280, 800 }; // logical pixels
        f32 Scale = 1.0f;
        bool SystemDark = true;
        bool ReducedMotion = false;
    };

    // Creates the app's context; the first frame runs on the first Step.
    Host* Create(const HostDesc& desc);
    // Runs the app's Shutdown and releases the host.
    void Destroy(Host* host);

    // Where input goes. A frame dispatches everything posted before it.
    EventQueue::Queue* GetEvents(Host* host);
    // The app's context, current after each Step. Reading another host's frame makes that one
    // current, so a caller driving several makes the one it reads current first.
    Context* GetContext(Host* host);

    // Advances the clock by deltaUs and runs one frame. Once the app has asked to shut down no
    // frame runs, and the last output is returned again.
    const FrameOutput& Step(Host* host, u64 deltaUs);
    // The output of the last frame; ShutdownRequested once the app has asked to stop.
    const FrameOutput& GetLastOutput(Host* host);

    // Changes the viewport, in logical pixels, from the next frame on.
    void Resize(Host* host, Size32 size, f32 scale);
    Size32 GetSize(Host* host);
    f32 GetScale(Host* host);

    // Copies the part of the last frame inside region, in physical pixels, clipped to the frame.
    // Pixels is null when nothing has been drawn or the region misses the frame.
    Renderer::FramePixels ReadFrame(Host* host, Rect32 region, SArena* arena);
}
