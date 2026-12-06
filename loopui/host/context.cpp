#include "loopui/pch.h"
#include "loopui/host/context_internal.h"
#include "loopui/host/settings_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/http/http_internal.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/logging/logger_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/tasks/tasks_internal.h"
#include "loopui/host/debug_overlay_internal.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/ui_internal.h"

namespace Host
{
    namespace
    {
        constexpr u64 c_maxFrameDeltaUs = 100000;

        struct ProcessState
        {
            SArena* Arena = nullptr;
            bool Graphics = false;
            bool ShutdownBegun = false;
        };
        ProcessState* g_process = nullptr;
    }

    void InitializeProcess(const ProcessDesc& desc)
    {
        S_FAIL_IF(g_process, S("The process is already initialized"));
        // Released last, after the check for arenas left live, so it isn't counted itself.
        SArena* arena = SArena_Create({ .Name = "process", .Flags = SArenaFlag::Untracked });
        g_process = SArena_Push<ProcessState>(arena);
        g_process->Arena = arena;
        g_process->Graphics = desc.Graphics;

        Crash::Install(desc.LogName ? desc.LogName : desc.AppName, desc.LogDirectory);
        Log::Initialize(desc.LogName ? desc.LogName : desc.AppName, desc.LogDirectory);
        Tasks::Initialize(arena);
        Http::Initialize(desc.AppName);
        Image::Initialize(arena);
        if (desc.Graphics) Renderer::Initialize(arena);
    }

    bool ResolveAppDataDirectory(const SChar* appName, const SChar* configured, SChar* outPath, u32 capacity)
    {
        if (!configured) return FileSystem::ResolveAppDataDirectory(appName, outPath, capacity);

        const u32 length = SStr_Length(configured);
        if (length == 0 || length >= capacity) return false;
        SStr_Copy(outPath, capacity, configured);
        return FileSystem::MakeDirectory(outPath);
    }

    void BeginProcessShutdown()
    {
        S_FAIL_IF(!g_process, S("The process is not initialized"));
        if (g_process->ShutdownBegun) return;
        g_process->ShutdownBegun = true;
        Tasks::BeginShutdown();
        Image::Internal::BeginShutdown();
        Http::Shutdown();
    }

    void ShutdownProcess()
    {
        BeginProcessShutdown();
        if (g_process->Graphics)
        {
            UI::Internal::ShutdownText();
            Renderer::Shutdown();
        }
        Tasks::Shutdown();
        Log::Shutdown();
        SArena* arena = g_process->Arena;
        g_process = nullptr;
        SArena_Release(arena);
    }

    struct Context
    {
        Config App = {};
        Services HostServices = {};
        EventQueue::Queue* Events = nullptr;
        SChar AppDataDirectory[FileSystem::MaxPathLength] = {};
        bool HasAppDataDirectory = false;
        bool Headless = false;
        u32 HeadlessFrame = 0;

        SArena* PermanentArena = nullptr;
        SArena* FrameArena = nullptr;

        Settings::Internal::State* Settings = nullptr;
        Icons::Internal::State* Icons = nullptr;
        UI::Internal::Context* Ui = nullptr;
        UI::Internal::FrameState* Frame = nullptr;
        UI::Input::Internal::State* Actions = nullptr;
        DebugOverlay::State* Overlay = nullptr;
        void* AppData = nullptr;

        UI::Environment Env = {};
        u64 FrameTimeUs = 0;
        u64 FrameDeltaUs = 0;
        bool HasFrameTime = false;
        u32 FrameReasons = 0;
        u64 DeadlineUs = 0;
        bool HasDeadline = false;
        bool ShutdownRequested = false;
        bool FrameOpen = false;
    };

    namespace
    {
        Context* g_current = nullptr;

        Context* Current()
        {
            S_FAIL_IF(!g_current, S("No runtime context is current"));
            return g_current;
        }

        void ResetFrameArena(Context* context) { SArena_Reset(context->FrameArena); }

        void CloseFrame(Context* context)
        {
            if (!context->FrameOpen) return;
            UI::Internal::EndFrameData();
            ResetFrameArena(context);
            context->FrameOpen = false;
        }

        void Dispatch(Context* context)
        {
            EventQueue::Event evt;
            while (EventQueue::Pop(context->Events, &evt))
            {
                if (evt.IsCall)
                {
                    evt.Fn(evt.Data);
                    continue;
                }
                if (context->Headless)
                {
                    Input::Internal::Drop::Release(evt.Input.DropPayload);
                    continue;
                }
                if (evt.Input.Kind == Input::EventKind::Text && (evt.Input.CodePoint < 32 || evt.Input.CodePoint == 0x7F)) continue;
                UI::Internal::PushEvent(evt.Input);
            }
        }

        FrameOutput FinishOutput(Context* context, FrameOutput output)
        {
            output.Reasons = context->FrameReasons;
            output.WakeAtUs = context->HasDeadline ? context->DeadlineUs : 0;
            output.ShutdownRequested = context->ShutdownRequested;
            return output;
        }

        void RecordPerf(Context* context, u64 frameStartTick, u64 buildTicks)
        {
            const u32 reasons = context->FrameReasons;
            Perf::Count(Perf::Counter::Requested, reasons != 0);
            Perf::Count(Perf::Counter::RequestedInput, (reasons & UI::FrameReason::Input) != 0);
            Perf::Count(Perf::Counter::RequestedAnimation, (reasons & UI::FrameReason::Animation) != 0);
            Perf::Count(Perf::Counter::RequestedLayout, (reasons & UI::FrameReason::Layout) != 0);
            Perf::Count(Perf::Counter::RequestedWindow, (reasons & UI::FrameReason::Window) != 0);

            const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
            const Renderer::FrameTimings timings = Renderer::GetFrameTimings();
            const f32 cpuMs = (f32)((f64)(Time::GetHighResTicks() - frameStartTick) * ticksToMs) - timings.WaitMs;
            Perf::EndFrame(cpuMs > 0.0f ? cpuMs : 0.0f, (f32)((f64)buildTicks * ticksToMs), timings.GpuMs, (u64)SArena_Peak(context->FrameArena));
        }
    }

    void BindContext(Context* context)
    {
        g_current = context;
        EventQueue::Bind(context ? context->Events : nullptr);
        Settings::Internal::Bind(context ? context->Settings : nullptr);
        Icons::Internal::Bind(context ? context->Icons : nullptr);
        Image::Internal::BindContext(context);
        UI::Internal::Bind(context ? context->Ui : nullptr);
        if (context && context->Frame) UI::Internal::BindFrameState(context->Frame);
        UI::Input::Internal::Bind(context ? context->Actions : nullptr);
        DebugOverlay::Bind(context ? context->Overlay : nullptr);
    }

    Context* CreateContext(const ContextDesc& desc)
    {
        S_FAIL_IF(!desc.App || !desc.Events, S("A context needs an app and an event queue"));
        S_FAIL_IF(!desc.Headless && !desc.App->Build, S("An app with UI needs a Build callback"));

        // One of each per context, holding the app's data at its scale: reserved generously, once.
        SArena* permanentArena = SArena_Create({ .Name = "permanent", .Reserve = 16ULL << 30 });
        Context* context = SArena_Push<Context>(permanentArena);
        context->PermanentArena = permanentArena;
        // Kept to the recent peak; debug builds guard it, so memory kept past a frame faults.
        context->FrameArena = SArena_Create({ .Name = "frame", .Reserve = 16ULL << 30, .Trim = SArenaTrim::Adaptive, .RetainFloor = 256 * 1024,
            .TrimMinimum = 1024 * 1024, .GuardResets = Host::Internal::c_frameMemory });
        context->App = *desc.App;
        context->HostServices = desc.Services;
        context->Events = desc.Events;
        context->Env = desc.Environment;
        context->Headless = desc.Headless;
        if (desc.AppDataDirectory)
        {
            SStr_Copy(context->AppDataDirectory, desc.AppDataDirectory);
            context->HasAppDataDirectory = true;
        }
        const SChar* appDataDirectory = context->HasAppDataDirectory ? context->AppDataDirectory : nullptr;
        SArena* arena = context->PermanentArena;

        BindContext(context);
        context->Settings = Settings::Internal::Create(arena, appDataDirectory);
        Settings::Internal::Bind(context->Settings);
        context->Icons = Icons::Internal::Create(arena);
        Icons::Internal::Bind(context->Icons);
        const UI::Internal::HostCallbacks callbacks = {
            .User = context,
            .RequestNextFrame = [](void* user, u32 reason) { ((Context*)user)->FrameReasons |= reason; },
            .RequestFrameAfter =
                [](void* user, u64 delayUs)
                {
                    Context* ctx = (Context*)user;
                    const u64 deadlineUs = delayUs > UINT64_MAX - ctx->FrameTimeUs ? UINT64_MAX : ctx->FrameTimeUs + delayUs;
                    if (!ctx->HasDeadline || deadlineUs < ctx->DeadlineUs)
                    {
                        ctx->DeadlineUs = deadlineUs;
                        ctx->HasDeadline = true;
                    }
                },
            .RequestWindowCommand =
                [](void* user, UI::WindowCommand cmd)
                {
                    const Services& services = ((Context*)user)->HostServices;
                    if (services.WindowCommand) services.WindowCommand(services.UserData, cmd);
                },
            .SetClipboardText =
                [](void* user, const SChar* text, u32 len)
                {
                    const Services& services = ((Context*)user)->HostServices;
                    return services.SetClipboardText && services.SetClipboardText(services.UserData, text, len);
                },
            .GetClipboardText =
                [](void* user, SArena* a, u32* outLen)
                {
                    const Services& services = ((Context*)user)->HostServices;
                    if (!services.GetClipboardText)
                    {
                        *outLen = 0;
                        return (SChar*)nullptr;
                    }
                    return services.GetClipboardText(services.UserData, a, outLen);
                },
            .SaveSettings = [](void*) { Settings::Save(); },
            .RequestSaveSettings = [](void*) { Settings::RequestSaveAfterInitialization(); },
        };
        if (context->Headless)
        {
            context->Frame = UI::Internal::CreateFrameState(arena, context->Env, callbacks);
            UI::Internal::BindFrameState(context->Frame);
        }
        else
        {
            context->Ui = UI::Internal::Create(arena, context->FrameArena, context->App.Themes, context->Env, callbacks);
            context->Actions = UI::Input::Internal::Create(arena, { UI::Internal::SaveSettings, UI::Internal::RequestSaveSettings });
            UI::Input::Internal::Bind(context->Actions);
            UI::Input::Internal::RegisterBuiltins();
            Settings::RegisterSection({ S("config"), UI::Settings::Internal::LoadConfig, UI::Settings::Internal::SaveConfig, nullptr });
            UI::Settings::Internal::ApplyTheme();
            Settings::RegisterSection({ S("hotkeys"), UI::Input::Internal::LoadBindings, UI::Input::Internal::SaveBindings, nullptr });
            context->Overlay = DebugOverlay::Create(arena);
            DebugOverlay::Bind(context->Overlay);
        }

        Crash::NoteFrame(SCurrentThreadId(), 0);
        Crash::NotePhase(Crash::Phase::Initialize);
        if (context->App.Initialize) context->App.Initialize(arena, context->FrameArena, appDataDirectory);
        Crash::NotePhase(Crash::Phase::None);
        if (context->Actions) UI::Input::Internal::CompleteRegistration();
        Settings::Internal::CompleteInitialization();
        return context;
    }

    void DestroyContext(Context* context)
    {
        BindContext(context);
        CloseFrame(context);
        Tasks::Internal::ReleaseQueue(context->Events);
        Http::Internal::ReleaseQueue(context->Events);
        Crash::NotePhase(Crash::Phase::Shutdown);
        if (context->App.Shutdown) context->App.Shutdown();
        Crash::NotePhase(Crash::Phase::None);
        Tasks::Internal::ReleaseQueue(context->Events);
        Http::Internal::ReleaseQueue(context->Events);
        if (context->Ui) UI::Internal::Destroy(context->Ui);
        Image::Internal::ReleaseOwnedBy(context);
        BindContext(nullptr);

        SArena_Release(context->FrameArena);
        SArena_Release(context->PermanentArena);
    }

    FrameOutput RunFrame(Context* context, const FrameInput& input)
    {
        const u64 frameStartTick = Time::GetHighResTicks();
        BindContext(context);
        CloseFrame(context);

        S_FAIL_IF(context->HasFrameTime && input.TimeUs < context->FrameTimeUs, S("Frame time must be monotonic"));
        context->FrameTimeUs = input.TimeUs;
        context->FrameDeltaUs = input.DeltaUs < c_maxFrameDeltaUs ? input.DeltaUs : c_maxFrameDeltaUs;
        context->HasFrameTime = true;
        context->FrameReasons = 0;
        if (context->HasDeadline && context->DeadlineUs <= input.TimeUs) context->HasDeadline = false;
        Tasks::Internal::Advance(context->Events);

        const bool systemAppearanceChanged = context->Env.SystemDark != input.Environment.SystemDark;
        context->Env = input.Environment;
        UI::Internal::SetFrameState(context->Env, context->FrameTimeUs, (f32)context->FrameDeltaUs / 1000.0f);

        FrameOutput output = {};
        if (context->Headless)
        {
            Crash::NoteFrame(SCurrentThreadId(), ++context->HeadlessFrame);
            Crash::NotePhase(Crash::Phase::Dispatch);
            Dispatch(context);
            Crash::NotePhase(Crash::Phase::Begin);
            if (!context->ShutdownRequested && context->App.Begin) context->App.Begin();
            Crash::NotePhase(Crash::Phase::None);
            ResetFrameArena(context);
            return FinishOutput(context, output);
        }

        S_FAIL_IF(!input.Target, S("A context with UI draws to a render target"));
        UI::Settings::Internal::SyncMotion();
        if (systemAppearanceChanged && UI::Settings::IsFollowingSystemTheme()) UI::Settings::Internal::RefreshTheme();
        UI::Theme::Internal::UpdateTransitions();
        Renderer::SetDefaultFont(UI::Theme::FontFamily(), (u16)UI::Theme::FontSize());

        const Color clearColor = UI::Theme::GetColor(UI::Theme::ColorToken::Background);
        Renderer::BeginFrame(input.Target, context->Env.Viewport, context->Env.Scale, clearColor);
        UI::Input::Internal::BeginFrame();
        UI::Internal::BeginFrame(context->Env.Viewport, context->Env.Scale, context->Env.DoubleClickTimeMs);

        Crash::NoteFrame(SCurrentThreadId(), UI::GetCurrentFrame());
        Crash::NotePhase(Crash::Phase::Dispatch);
        Dispatch(context);
        if (context->ShutdownRequested)
        {
            Crash::NotePhase(Crash::Phase::None);
            Renderer::CancelFrame();
            UI::Internal::EndFrameData();
            ResetFrameArena(context);
            return FinishOutput(context, output);
        }

        Crash::NotePhase(Crash::Phase::Begin);
        if (context->App.Begin) context->App.Begin();
        const u64 buildStartTick = Time::GetHighResTicks();
        Crash::NotePhase(Crash::Phase::Build);
        UI::Internal::Build();
        context->App.Build();
        UI::Internal::CheckBalanced(S("App::Build"));
        DebugOverlay::Build();
        const u64 buildEndTick = Time::GetHighResTicks();
        UI::Internal::EndFrame();
        UI::Internal::ReleaseTextFrameResources();
        if (!Renderer::EndFrame()) context->FrameReasons |= UI::FrameReason::Window;

        Crash::NotePhase(Crash::Phase::End);
        if (context->App.End) context->App.End();
        Crash::NotePhase(Crash::Phase::None);
        DebugOverlay::RecordFrame(frameStartTick);
        context->FrameOpen = true;
        if (Perf::IsEnabled()) RecordPerf(context, frameStartTick, buildEndTick - buildStartTick);

        output.Frame = UI::GetCurrentFrame();
        output.Cursor = UI::Internal::GetFrameCursor();
        output.Dark = UI::Settings::IsEffectiveThemeDark();
        output.DragAreas = UI::Internal::GetDragAreas(&output.DragAreaCount);
        const UI::Internal::DropAnswer drop = UI::Internal::GetDropAnswer();
        output.DropAcceptedKinds = drop.AcceptedKinds;
        output.DropEventsRead = drop.EventsRead;
        return FinishOutput(context, output);
    }

    void RequestShutdown() { Current()->ShutdownRequested = true; }

    void SetAppData(void* data) { Current()->AppData = data; }

    void* GetAppData() { return Current()->AppData; }
}
