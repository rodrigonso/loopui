#pragma once
#include "loopui/core/types/schar.h"
#include "loopui/host/app.h"
#include "loopui/host/host.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/ui/frame.h"

namespace Renderer
{
    struct Target;
}

namespace Host
{
    struct ProcessDesc
    {
        const SChar* AppName = LOOPUI_S("App");
        const SChar* LogName = nullptr;
        const SChar* LogDirectory = nullptr;
        bool Graphics = true;
    };

    void InitializeProcess(const ProcessDesc& desc);
    bool ResolveAppDataDirectory(const SChar* appName, const SChar* configured, SChar* outPath, u32 capacity);
    void BeginProcessShutdown();
    void ShutdownProcess();

    struct Context;

    struct Services
    {
        void* UserData = nullptr;
        bool (*SetClipboardText)(void* userData, const SChar* text, u32 length) = nullptr;
        SChar* (*GetClipboardText)(void* userData, SArena* arena, u32* outLength) = nullptr;
        void (*WindowCommand)(void* userData, UI::WindowCommand command) = nullptr;
    };

    struct ContextDesc
    {
        const Config* App = nullptr;
        const SChar* AppDataDirectory = nullptr;
        EventQueue::Queue* Events = nullptr;
        Services Services = {};
        UI::Environment Environment = {};
        bool Headless = false;
    };

    Context* CreateContext(const ContextDesc& desc);
    void DestroyContext(Context* context);
    void BindContext(Context* context);

    struct FrameInput
    {
        u64 TimeUs = 0;
        u64 DeltaUs = 0;
        UI::Environment Environment = {};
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
        u32 DropAcceptedKinds = 0;
        u32 DropEventsRead = 0;
        bool ShutdownRequested = false;
    };

    FrameOutput RunFrame(Context* context, const FrameInput& input);
}

namespace Host::Internal
{
    inline constexpr const char* c_frameMemory =
        "frame memory that has been reset. Memory from UI::GetArena(), and the frame arena App::Initialize is given, lasts until the "
        "next frame begins: a pointer or an SString was kept from an earlier frame. Keep what must last in the permanent arena.";
}
