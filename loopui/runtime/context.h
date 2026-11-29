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

namespace Runtime
{
    struct Context;

    inline constexpr const char* c_frameMemory =
        "frame memory that has been reset. Memory from UI::GetArena(), and the frame arena App::Initialize is given, lasts until the "
        "next frame begins: a pointer or an SString was kept from an earlier frame. Keep what must last in the permanent arena.";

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
        const SChar* AppDataDirectory = nullptr;
        EventQueue::Queue* Events = nullptr;
        Services Services = {};
        Environment Environment = {};
        bool Headless = false;
    };

    Context* CreateContext(const ContextDesc& desc);
    void DestroyContext(Context* context);
    void MakeCurrent(Context* context);

    struct FrameInput
    {
        u64 TimeUs = 0;
        u64 DeltaUs = 0;
        Environment Environment = {};
        Renderer::Target* Target = nullptr;
    };

    struct FrameOutput
    {
        u32 Frame = 0;
        u32 Reasons = 0;
        u64 WakeAtUs = 0;
        Windowing::Cursor Cursor = Windowing::Cursor::Arrow;
        bool Dark = true;
        // Window regions that drag the window, in logical pixels. Valid until the next frame.
        const Rect32* DragAreas = nullptr;
        u32 DragAreaCount = 0;
        // DropKind mask accepted by the element under a drag from another app (0 when refused),
        // for the OS's drop feedback and reading only the kinds the target wants, having read this
        // many of the drag's events in all.
        u32 DropAcceptedKinds = 0;
        u32 DropEventsRead = 0;
        bool ShutdownRequested = false;
    };

    FrameOutput Frame(Context* context, const FrameInput& input);
}
