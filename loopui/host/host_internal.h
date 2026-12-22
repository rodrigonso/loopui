#pragma once
#include "loopui/core/time.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/host/app.h"
#include "loopui/host/host.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/runtime/context_internal.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/frame.h"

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
        void (*WindowCommand)(void* userData, UI::WindowCommand command) = nullptr;
    };

    // Owned by the live grant and read by the host on the frame thread.
    struct AutomationDriver
    {
        u64 Generation = 0;
        u64 ExpiresUs = 0;
        u64 ObservedRevision = 0;
        u64 LastInputUs = 0;
        bool Connected = false;
        AutomationActionKind InputAction = AutomationActionKind::None;

        bool Acting() const { return InputAction != AutomationActionKind::None; }
        bool Active(u64 generation, u64 nowUs) const { return Generation == generation && nowUs < ExpiresUs; }
        bool NeedsObservation(u64 revision) const { return ObservedRevision != revision; }
    };

    struct AppServices
    {
        Runtime::Services Runtime = {};
        const AutomationDriver* Driver = nullptr;
    };

    struct ContextDesc
    {
        const Config* App = nullptr;
        const SChar* AppDataDirectory = nullptr;
        EventQueue::Queue* Events = nullptr;
        Windowing::Handle Window = {};
        Services Services = {};
        AppServices Hooks = {};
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
        Windowing::FrameToken Token = {};
        UI::WindowMaterial WindowPreset = UI::WindowMaterial::Solid;
    };

    struct FrameRequester
    {
        UI::ElementID ElementID = {};
        u32 Reasons = 0;
    };

    struct FrameOutput
    {
        static constexpr u32 MaxRequesters = 8;

        u32 Frame = 0;
        u32 Reasons = 0;
        FrameRequester Requesters[MaxRequesters] = {};
        u32 RequesterCount = 0;
        u64 WakeAtUs = 0;
        u64 InputRevision = 0;
        Windowing::Cursor Cursor = Windowing::Cursor::Arrow;
        Windowing::Appearance Appearance = {};
        Windowing::AppBarLayout AppBar = {};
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

namespace Host
{
    struct Instance;

    struct OffscreenDesc
    {
        const Config* App = nullptr;
        const SChar* AppDataDirectory = nullptr;
        Size32 Size = { 1280, 800 };
        f32 Scale = 1.0f;
        bool SystemDark = true;
        bool ReducedMotion = false;
        // The local time the app sees at its first frame, which then moves with frame time. Year 0
        // takes the system's time. The clock is the process's: one instance at a time sets it.
        Time::DateTime Clock = {};
        // Signalled when anything is posted to the event queue, from any thread.
        SEvent* Wake = nullptr;
    };

    Instance* CreateOffscreen(const OffscreenDesc& desc);
    void Destroy(Instance* instance);

    void DestroyApp(Instance* instance, const void* unloadingModuleBase = nullptr, u64 unloadingModuleSize = 0);
    void CreateApp(Instance* instance, const Config* app, const SChar* appDataDirectory, const AppServices& hooks);

    void SetAppServices(Instance* instance, const AppServices& hooks);

    struct AutomationDecision
    {
        AutomationRequest Pending = {};
        u64 ExpiresUs = 0;
        bool Allowed = false;
    };

    // The host updates the decision as frames run. Keep the executable alive while pending.
    const AutomationDecision& BeginAutomationRequest(Instance* instance, u64 processId, const SChar* executable);
    u64 AutomationGeneration(Instance* instance);
    AutomationState GetAutomationState(Instance* instance, u64* actionWaitUs = nullptr);
    void NotifyAutomationAction(Instance* instance, const AutomationAction& action);

    struct WindowHooks
    {
        void* User = nullptr;
        void (*Started)(void* user, Instance* instance) = nullptr;
        void (*Between)(void* user) = nullptr;
        void (*Stopping)(void* user) = nullptr;
    };
    int RunWindow(const Config& config, const WindowHooks& hooks);
    EventQueue::Queue* GetEvents(Instance* instance);
    Context* GetContext(Instance* instance);

    // Moves an offscreen clock on without a frame, as when no frame was due.
    void AdvanceClock(Instance* instance, u64 deltaUs);
    const FrameOutput& Step(Instance* instance, u64 deltaUs);
    const FrameOutput& GetLastOutput(Instance* instance);
    const UI::Environment& GetEnvironment(Instance* instance);
    // The window thread can publish a newer request while this frame is being rendered.
    Windowing::BackdropState GetFrameBackdrop(Instance* instance);
    Image::Pixels ReadFrame(Instance* instance, Rect32 region, SArena* arena);

    void Resize(Instance* instance, Size32 size, f32 scale);
    Size32 GetSize(Instance* instance);
    f32 GetScale(Instance* instance);

    // The OS settings the app sees from the next frame, as when a person changes them.
    void SetSystemDark(Instance* instance, bool dark);
    void SetReducedMotion(Instance* instance, bool reduced);

    // The app's local time: Time::GetLocalDateTime. Setting it moves it there; it keeps moving with frame time.
    void SetClock(Instance* instance, const Time::DateTime& time);
    Time::DateTime GetClock(Instance* instance);
}
