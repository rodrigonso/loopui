#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/runtime/app.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/runtime.h"

namespace Renderer
{
    struct Target;
}

// The boundary between an app and whatever drives it.
//
// A context owns everything one running app needs: its UI tree and focus, theme, settings,
// actions and input state, frame arenas and frame clock. It does nothing on its own. A host
// creates it, feeds it input through its event queue, and calls Frame when a frame is due,
// passing the time, the environment and where to draw. Frame runs the app's callbacks and
// returns what the host needs to act on.
//
// Window, headless and offscreen hosts are all written against this, so the framework has one
// frame loop body and the hosts differ only in where time, input and pixels come from.
//
// One thread drives a context: the one that creates it. Contexts can be created and destroyed
// in sequence on one thread, which is how tests isolate cases; the most recently created or
// framed context is current for every call in loopui/runtime/runtime.h.
namespace Runtime
{
    struct Context;

    // What a crash report says of a fault in memory a context's frame arena has reset. Debug
    // builds guard the arena (SArena_GuardResets), so that use of it after its frame faults.
    inline constexpr const char* c_frameMemory =
        "frame memory that has been reset. Memory from UI::GetArena(), and the frame arena App::Initialize is given, lasts until the "
        "next frame begins: a pointer or an SString was kept from an earlier frame. Keep what must last in the permanent arena.";

    // What the host does on the app's behalf.
    struct Services
    {
        void* User = nullptr;
        bool (*SetClipboardText)(void* user, const SChar* text, u32 length) = nullptr;
        SChar* (*GetClipboardText)(void* user, SArena* arena, u32* outLength) = nullptr;
        void (*WindowCommand)(void* user, WindowCommand command) = nullptr;
    };

    struct ContextDesc
    {
        const Config* App = nullptr;
        // Null when nothing persists: settings are neither loaded nor saved, and the app's
        // Initialize receives null.
        const SChar* AppDataDirectory = nullptr;
        EventQueue::Queue* Events = nullptr;
        Services Services = {};
        // The environment before the first frame, so the app's Initialize sees the theme the
        // first frame will use.
        Environment Environment = {};
        // No UI: frames dispatch the queue and call the app's Begin, and nothing is built or
        // drawn. For background processes.
        bool Headless = false;
    };

    Context* CreateContext(const ContextDesc& desc);
    // Runs the app's Shutdown and releases everything the context owns. Tasks and requests it
    // started are dropped without their completions, so the host can free the queue after.
    void DestroyContext(Context* context);
    void MakeCurrent(Context* context);

    struct FrameInput
    {
        u64 TimeUs = 0;
        // Zero for a frame reached after an idle wait, so idle time does not advance animation.
        u64 DeltaUs = 0;
        Environment Environment = {};
        // Where the frame is drawn. Null only for a headless context.
        Renderer::Target* Target = nullptr;
    };

    struct FrameOutput
    {
        u32 Frame = 0;
        // Why the next frame is wanted as soon as possible; zero when the app is idle.
        u32 Reasons = 0;
        // A frame wanted at a time; zero when none is scheduled.
        u64 WakeAtUs = 0;
        Windowing::Cursor Cursor = Windowing::Cursor::Arrow;
        // Whether the app's theme is dark, so the window's chrome can match it.
        bool Dark = true;
        // Window regions that drag the window, in logical pixels. Valid until the next frame.
        const Rect32* DragAreas = nullptr;
        u32 DragAreaCount = 0;
        bool ShutdownRequested = false;
    };

    // Runs one frame of the app. The completed frame's UI tree stays readable, through the UI
    // API and UI::CaptureFrame, until the next Frame call on the context.
    FrameOutput Frame(Context* context, const FrameInput& input);
}
