#include "loopui/pch.h"
#include "loopui/host/host_internal.h"
#include "loopui/host/debug_overlay_internal.h"
#include "loopui/host/settings_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time_internal.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/logging/logger_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/renderer/icons/icons_internal.h"
#include "loopui/renderer/image_internal.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/runtime/clipboard_internal.h"
#include "loopui/runtime/desktop_internal.h"
#include "loopui/runtime/http_internal.h"
#include "loopui/runtime/tasks_internal.h"
#include "loopui/ui/materials.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/ui_internal.h"
#include <atomic>

namespace Host
{
    namespace
    {
        constexpr u64 c_maxFrameDeltaUs = 100000;
        constexpr u64 c_minHeadlessFrameIntervalUs = 4000;
        constexpr u64 c_wakeFrameDeltaUs = 16667;
        constexpr u64 c_userQuietUs = 500000;
        constexpr u64 c_automationRequestTimeoutUs = 60000000;

        struct ShutdownMonitor
        {
            SThread Reporter;
            SEvent Done;

            void Start()
            {
                Runtime::NoteShutdown("stopping services");
                Done = {};
                SThreadStart(&Reporter, [](void* user)
                {
                    auto* monitor = static_cast<ShutdownMonitor*>(user);
                    if (SEventWaitFor(&monitor->Done, 2000)) return;
                    const auto status = Runtime::ReadShutdownStatus();
                    if (status.Id == UINT32_MAX) Log::Warn("Shutdown still waiting after 2 seconds: %s", status.Phase);
                    else Log::Warn("Shutdown still waiting after 2 seconds: %s (id %u)", status.Phase, status.Id);
                    Log::Internal::FlushDeferred();
                }, this);
            }

            void Stop()
            {
                SEventSignal(&Done);
                SThreadJoin(&Reporter);
            }
        };

        struct ProcessState
        {
            SArena* Arena = nullptr;
            bool Graphics = false;
            bool ShutdownBegun = false;
            ShutdownMonitor Monitor;
        };
        ProcessState* g_process = nullptr;
    }

    void InitializeProcess(const ProcessDesc& desc)
    {
        S_FAIL_IF(g_process, S("The process is already initialized"));
        SArena* arena = SArena_Create({ .Name = "process", .Flags = SArenaFlag::Untracked });
        g_process = SArena_Push<ProcessState>(arena);
        g_process->Arena = arena;
        g_process->Graphics = desc.Graphics;

        const SChar* logName = desc.LogName ? desc.LogName : desc.AppName;
        Crash::Install(logName, desc.LogDirectory);
        Log::Initialize(logName, desc.LogDirectory);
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
        g_process->Monitor.Start();
        Tasks::BeginShutdown();
        Image::Internal::BeginShutdown();
        Http::BeginShutdown();
        Runtime::NoteShutdown("host services");
    }

    void ShutdownProcess()
    {
        BeginProcessShutdown();
        Http::Shutdown();
        Runtime::NoteShutdown("renderer");
        if (g_process->Graphics)
        {
            UI::Internal::ShutdownProcess();
            Renderer::Shutdown();
        }
        Runtime::NoteShutdown("task backend");
        Tasks::Shutdown();
        Image::Shutdown();
        Runtime::NoteShutdown("logging");
        Log::Shutdown();
        g_process->Monitor.Stop();
        SArena* arena = g_process->Arena;
        g_process = nullptr;
        SArena_Release(arena);
    }

    struct Gestures
    {
        u32 Buttons = 0;
        u32 Contacts = 0;
        Input::Key Keys[16] = {};
        u32 KeyCount = 0;
        bool Scrolling = false;
        bool Magnifying = false;
        bool Dropping = false;

        bool Held() const { return Buttons || Contacts || KeyCount || Scrolling || Magnifying || Dropping; }
        bool IsStrayRelease(const Input::Event& event) const;
        bool Track(const Input::Event& event);

    private:
        static u32 ButtonBit(const Input::Event& event) { return 1u << (u8)event.PointerButton; }
        u32 FindKey(Input::Key key) const;
        void TrackKey(const Input::Event& event);
    };

    u32 Gestures::FindKey(Input::Key key) const
    {
        u32 index = 0;
        while (index < KeyCount && Keys[index] != key) ++index;
        return index;
    }

    void Gestures::TrackKey(const Input::Event& event)
    {
        const u32 index = FindKey(event.Key);
        if (event.KeyPhase != Input::KeyPhase::Release)
        {
            if (index == KeyCount && KeyCount < LoopUI::ArrayCount(Keys)) Keys[KeyCount++] = event.Key;
        }
        else if (event.Key == Input::Keys::SuperLeft || event.Key == Input::Keys::SuperRight) KeyCount = 0;
        else if (index < KeyCount) Keys[index] = Keys[--KeyCount];
    }

    bool Gestures::IsStrayRelease(const Input::Event& event) const
    {
        using Input::EventKind;
        switch (event.Kind)
        {
        case EventKind::PointerUp: return !(Buttons & ButtonBit(event));
        case EventKind::TouchUp:
        case EventKind::TouchCancel: return !Contacts;
        case EventKind::Key: return event.KeyPhase == Input::KeyPhase::Release && FindKey(event.Key) == KeyCount;
        default: return false;
        }
    }

    bool Gestures::Track(const Input::Event& event)
    {
        using Input::EventKind;
        using Input::GesturePhase;
        switch (event.Kind)
        {
        case EventKind::None: return false;
        case EventKind::MouseMove: return Buttons != 0;
        case EventKind::PointerDown: Buttons |= ButtonBit(event); break;
        case EventKind::PointerUp: Buttons &= ~ButtonBit(event); break;
        case EventKind::TouchDown: ++Contacts; break;
        case EventKind::TouchUp:
        case EventKind::TouchCancel: if (Contacts) --Contacts; break;
        case EventKind::Key: TrackKey(event); break;
        case EventKind::Scroll:
        case EventKind::Magnify:
        {
            bool& active = event.Kind == EventKind::Scroll ? Scrolling : Magnifying;
            if (event.GesturePhase != GesturePhase::None)
                active = event.GesturePhase != GesturePhase::Ended && event.GesturePhase != GesturePhase::Cancelled;
            break;
        }
        case EventKind::DropEnter: Dropping = true; break;
        case EventKind::DropLeave:
        case EventKind::Drop: Dropping = false; break;
        case EventKind::InputReset:
        {
            const bool held = Held();
            *this = {};
            return held;
        }
        case EventKind::TouchMove:
        case EventKind::Text:
        case EventKind::DropMove: break;
        }
        return true;
    }

    struct Context
    {
        Config App = {};
        Services HostServices = {};
        Runtime::Context Runtime = {};
        const AutomationDriver* Driver = nullptr;
        u32 HeadlessFrame = 0;

        SArena* PermanentArena = nullptr;
        SArena* FrameArena = nullptr;

        Settings::Internal::State* Settings = nullptr;
        Icons::Internal::State* Icons = nullptr;
        UI::Internal::Context* Ui = nullptr;
        UI::Internal::FrameState* Frame = nullptr;
        DebugOverlay::State* Overlay = nullptr;
        void* AppData = nullptr;

        UI::Environment Env = {};
        u64 FrameTimeUs = 0;
        u32 FrameReasons = 0;
        FrameRequester FrameRequesters[FrameOutput::MaxRequesters] = {};
        u32 FrameRequesterCount = 0;
        u64 DeadlineUs = 0;
        bool ShutdownRequested = false;
        bool FrameOpen = false;

        u64 AutomationGeneration = 0;
        AutomationPermissionMode PermissionMode = AutomationPermissionMode::Deny;
        AutomationDecision AttachDecision = {};
        u64 NextRequestId = 0;
        u64 AutomationActionDelayUs = 0;
        u64 InputRevision = 0;
        u64 UserQuietAtUs = 0;
        Gestures NativeGestures = {};
        Gestures SyntheticGestures = {};
        Point32 DriverPosition = {};
        bool HasDriverPosition = false;
        Point32 NativePosition = { -32768, -32768 };
        bool AutomatedPointer = false;
    };

    namespace
    {
        thread_local Context* g_current = nullptr;

        Context* Current()
        {
            S_FAIL_IF(!g_current, S("No host context is current"));
            return g_current;
        }

        void CloseFrame(Context* context)
        {
            if (!context->FrameOpen) return;
            UI::Internal::EndFrameData();
            SArena_Reset(context->FrameArena);
            context->FrameOpen = false;
        }

        void RequestClose()
        {
            if (Current()->App.CloseRequested) Current()->App.CloseRequested();
            else RequestShutdown();
        }

        u64 NowUs() { return Time::GetTickCountUs(); }

        AutomationState ReadAutomation(const Context* context, u64* actionWaitUs = nullptr)
        {
            if (actionWaitUs) *actionWaitUs = 0;
            const auto* driver = context->Driver;
            const u64 now = driver ? EventQueue::Now(context->Runtime.Events) : 0;
            if (!driver || !driver->Active(context->AutomationGeneration, now))
                return { .PendingRequest = context->AttachDecision.Pending };

            if (actionWaitUs && driver->LastInputUs)
            {
                const u64 elapsed = now - driver->LastInputUs;
                if (elapsed < context->AutomationActionDelayUs) *actionWaitUs = context->AutomationActionDelayUs - elapsed;
            }
            AutomationActivity activity = AutomationActivity::Idle;
            if (context->NativeGestures.Held() || now < context->UserQuietAtUs) activity = AutomationActivity::Yielding;
            else if (driver->NeedsObservation(context->InputRevision)) activity = AutomationActivity::Observing;
            else if (driver->Acting()) activity = AutomationActivity::Acting;
            return { .Authorized = true, .Connected = driver->Connected, .Activity = activity,
                .HasPointer = context->HasDriverPosition, .PointerPosition = context->DriverPosition,
                .PointerButtons = context->SyntheticGestures.Buttons, .PendingRequest = context->AttachDecision.Pending };
        }

        void Deliver(Context* context, const EventQueue::Event& evt)
        {
            using Input::EventKind;
            const auto& input = evt.Input;
            const auto kind = input.Kind;
            const auto* driver = context->Driver;
            const bool acting = driver && driver->Acting();
            if (context->Runtime.Headless || (evt.Automated && acting && driver->NeedsObservation(context->InputRevision)))
            {
                Input::Internal::Drop::Release(input.DropPayload);
                return;
            }
            if (kind == EventKind::Text && (input.CodePoint < 32 || input.CodePoint == 0x7F)) return;
            if (evt.Automated)
            {
                UI::Internal::PushEvent(input);
                if (!acting) return;
                context->SyntheticGestures.Track(input);
                if (kind == EventKind::MouseMove)
                {
                    context->AutomatedPointer = true;
                    context->DriverPosition = UI::GetMousePosition();
                    context->HasDriverPosition = true;
                }
                return;
            }

            const bool stray = context->NativeGestures.IsStrayRelease(input);
            if (stray && context->SyntheticGestures.Held()) return;
            const bool byUser = context->NativeGestures.Track(input) && !stray;
            if (byUser || (kind == EventKind::InputReset && context->SyntheticGestures.Held()))
            {
                ++context->InputRevision;
                context->UserQuietAtUs = EventQueue::Now(context->Runtime.Events) + c_userQuietUs;
                if (context->SyntheticGestures.Held())
                {
                    if (kind != EventKind::InputReset)
                        UI::Internal::PushEvent({ .Kind = EventKind::InputReset, .TimestampUs = input.TimestampUs });
                    context->SyntheticGestures = {};
                }
            }
            if (kind == EventKind::MouseMove)
            {
                context->NativePosition = input.Position;
                if (context->AutomatedPointer && acting && !driver->NeedsObservation(context->InputRevision)) return;
                context->AutomatedPointer = false;
            }
            else if (context->AutomatedPointer &&
                (kind == EventKind::PointerDown || kind == EventKind::Scroll || kind == EventKind::Magnify))
            {
                UI::Internal::PushEvent({ .Kind = EventKind::MouseMove, .Position = context->NativePosition, .TimestampUs = input.TimestampUs });
                context->AutomatedPointer = false;
            }
            UI::Internal::PushEvent(input);
        }

        void Dispatch(Context* context)
        {
            auto* queue = context->Runtime.Events;
            const u32 count = EventQueue::PendingCount(queue);
            Desktop::Internal::Dispatch();
            EventQueue::Event evt;
            for (u32 i = 0; i < count && EventQueue::Pop(queue, &evt); ++i)
            {
                if (evt.Fn) evt.Fn(evt.Data);
                else Deliver(context, evt);
            }
        }

        Renderer::FrameBackground WindowBackground(const FrameInput& input, bool windowed)
        {
            const auto preset = windowed ? input.WindowPreset : UI::Settings::GetWindowMaterial();
            const Color background = UI::Theme::GetColor(UI::Theme::ColorToken::Background);
            if (preset == UI::WindowMaterial::Solid) return { background };

            const auto style = UI::Materials::GetWindowPreset(preset);
            if (input.Environment.WindowMaterial == UI::WindowMaterial::Solid) return { style.FallbackColor.Or(background) };
            return { style.TintColor.Or(background).WithOpacity(style.ResolvedTintOpacity(preset)), Renderer::AlphaMode::Premultiplied };
        }

        void RequestNextFrame(void* user, u32 reason)
        {
            auto* context = static_cast<Context*>(user);
            context->FrameReasons |= reason;
            const UI::ElementID id = context->Ui ? UI::Internal::CurrentFrameElementID() : UI::ElementID{};
            for (u32 i = 0; i < context->FrameRequesterCount; ++i)
            {
                FrameRequester& requester = context->FrameRequesters[i];
                if (requester.ElementID != id) continue;
                requester.Reasons |= reason;
                return;
            }
            if (context->FrameRequesterCount < FrameOutput::MaxRequesters)
                context->FrameRequesters[context->FrameRequesterCount++] = { id, reason };
        }

        void RequestFrameAfter(void* user, u64 delayUs)
        {
            auto* context = static_cast<Context*>(user);
            const u64 now = context->FrameTimeUs;
            const u64 deadline = delayUs > UINT64_MAX - now ? UINT64_MAX : now + delayUs;
            if (!context->DeadlineUs || deadline < context->DeadlineUs) context->DeadlineUs = deadline;
        }

        FrameOutput FinishOutput(Context* context, FrameOutput output)
        {
            output.Reasons = context->FrameReasons;
            output.RequesterCount = context->FrameRequesterCount;
            for (u32 i = 0; i < context->FrameRequesterCount; ++i) output.Requesters[i] = context->FrameRequesters[i];
            output.WakeAtUs = context->DeadlineUs;
            output.InputRevision = context->InputRevision;
            const auto wakeAt = [&](u64 timeUs)
            {
                if (timeUs > context->FrameTimeUs && (!output.WakeAtUs || timeUs < output.WakeAtUs)) output.WakeAtUs = timeUs;
            };
            wakeAt(context->AttachDecision.ExpiresUs);
            if (const auto* driver = context->Driver)
            {
                wakeAt(driver->ExpiresUs);
                if (!context->NativeGestures.Held() && context->UserQuietAtUs < driver->ExpiresUs) wakeAt(context->UserQuietAtUs);
            }
            output.ShutdownRequested = context->ShutdownRequested;
            if (!context->Runtime.Window.IsValid() && context->Runtime.Desktop.First) output.Reasons |= UI::FrameReason::Input;
            return output;
        }

        void RecordPerf(Context* context, u64 frameStartTick, u64 buildTicks)
        {
            const u32 reasons = context->FrameReasons;
            Perf::Count(Perf::Counter::Requested, reasons != 0);
            Perf::Count(Perf::Counter::RequestedInput, (reasons & UI::FrameReason::Input) != 0);
            Perf::Count(Perf::Counter::RequestedAnimation, (reasons & UI::FrameReason::Animation) != 0);
            Perf::Count(Perf::Counter::RequestedDecorative, (reasons & UI::FrameReason::Decorative) != 0);
            Perf::Count(Perf::Counter::RequestedLayout, (reasons & UI::FrameReason::Layout) != 0);
            Perf::Count(Perf::Counter::RequestedWindow, (reasons & UI::FrameReason::Window) != 0);

            const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
            const Renderer::FrameTimings timings = Renderer::GetFrameTimings();
            const f32 cpuMs = (f32)((f64)(Time::GetHighResTicks() - frameStartTick) * ticksToMs) - timings.WaitMs;
            Perf::EndFrame(cpuMs > 0.0f ? cpuMs : 0.0f, (f32)((f64)buildTicks * ticksToMs), timings.GpuMs,
                (u64)SArena_Peak(context->FrameArena));
        }

        void WakeEvent(void* user) { SEventSignal((SEvent*)user); }

        bool WaitForFrame(SEvent* wake, const FrameOutput& last, u64 maxWaitUs)
        {
            if (last.Reasons) return false;
            if (!last.WakeAtUs && !maxWaitUs)
            {
                SEventWait(wake);
                return true;
            }

            const u64 now = NowUs();
            if (last.WakeAtUs && last.WakeAtUs <= now) return false;
            u64 remainingUs = last.WakeAtUs ? last.WakeAtUs - now : maxWaitUs;
            if (maxWaitUs && remainingUs > maxWaitUs) remainingUs = maxWaitUs;
            const u64 timeoutMs = remainingUs / 1000 + (remainingUs % 1000 != 0 ? 1 : 0);
            SEventWaitFor(wake, timeoutMs > UINT32_MAX ? UINT32_MAX : (u32)timeoutMs);
            return true;
        }
    }

    void BindContext(Context* context)
    {
        g_current = context;
        Runtime::Bind(context ? &context->Runtime : nullptr);
        Settings::Internal::Bind(context ? context->Settings : nullptr);
        Icons::Internal::Bind(context ? context->Icons : nullptr);
        Image::Internal::BindContext(context);
        UI::Internal::Bind(context ? context->Ui : nullptr);
        if (context && context->Frame) UI::Internal::BindFrameState(context->Frame);
    }

    Context* CreateContext(const ContextDesc& desc)
    {
        S_FAIL_IF(!desc.App || !desc.Events, S("A context needs an app and an event queue"));
        S_FAIL_IF(!desc.Headless && !desc.App->Build, S("An app with UI needs a Build callback"));

        SArena* arena = SArena_Create({ .Name = "permanent", .Reserve = 16ULL << 30 });
        Context* context = SArena_Push<Context>(arena);
        context->PermanentArena = arena;
        context->FrameArena = SArena_Create({ .Name = "frame", .Reserve = 16ULL << 30, .Trim = SArenaTrim::Adaptive, .RetainFloor = 256 * 1024,
            .TrimMinimum = 1024 * 1024, .GuardResets = Host::Internal::c_frameMemory });
        context->App = *desc.App;
        context->HostServices = desc.Services;
        context->Runtime = { .Events = desc.Events, .Window = desc.Window, .Headless = desc.Headless, .Hooks = desc.Hooks.Runtime };
        EventQueue::OpenCalls(desc.Events);
        context->Driver = desc.Hooks.Driver;
        context->Env = desc.Environment;
        const SChar* appDataDirectory = desc.AppDataDirectory
            ? SArena_PushCopy(arena, desc.AppDataDirectory, SStr_Length(desc.AppDataDirectory) + 1) : nullptr;

        BindContext(context);
        context->Settings = Settings::Internal::Create(arena, appDataDirectory);
        Settings::Internal::Bind(context->Settings);
        context->Icons = Icons::Internal::Create(arena);
        Icons::Internal::Bind(context->Icons);
        const UI::Internal::HostCallbacks callbacks = {
            .User = context,
            .RequestNextFrame = RequestNextFrame,
            .RequestFrameAfter = RequestFrameAfter,
            .RequestWindowCommand =
                [](void* user, UI::WindowCommand cmd)
                {
                    const Services& services = ((Context*)user)->HostServices;
                    if (services.WindowCommand) services.WindowCommand(services.UserData, cmd);
                },
            .SaveSettings = Settings::Internal::SaveSections,
            .RequestSaveSettings = Settings::RequestSaveAfterInitialization,
        };
        if (desc.Headless)
        {
            context->Frame = UI::Internal::CreateFrameState(arena, context->Env, callbacks);
            UI::Internal::BindFrameState(context->Frame);
        }
        else
        {
            context->Ui = UI::Internal::Create(arena, context->FrameArena, context->Env, callbacks);
            Settings::RegisterSection({ S("config"), UI::Settings::Internal::LoadConfig, UI::Settings::Internal::SaveConfig, nullptr });
            Settings::RegisterSection({ S("hotkeys"), UI::Input::Internal::LoadBindings, UI::Input::Internal::SaveBindings, nullptr });
            context->Overlay = DebugOverlay::Create(arena);
        }

        Crash::NoteFrame(SCurrentThreadId(), 0);
        Crash::NotePhase(Crash::Phase::Initialize);
        if (context->App.Initialize) context->App.Initialize(arena, context->FrameArena, appDataDirectory);
        Crash::NotePhase(Crash::Phase::None);
        if (context->Ui) UI::Internal::CompleteInitialization();
        Settings::Internal::CompleteInitialization();
        return context;
    }

    void DestroyContext(Context* context)
    {
        BindContext(context);
        auto* events = context->Runtime.Events;
        EventQueue::CloseCalls(events);
        if (!g_process->ShutdownBegun)
        {
            g_process->Monitor.Start();
            Tasks::Internal::CancelQueue(events);
            Http::Internal::CancelQueue(events);
        }
        Runtime::NoteShutdown("desktop requests");
        Desktop::Internal::Shutdown();
        Runtime::NoteShutdown("closing frame");
        CloseFrame(context);
        Tasks::Internal::Drain(events);
        Http::Internal::Drain(events);
        Runtime::NoteShutdown("settings");
        Settings::Internal::Shutdown();
        Runtime::NoteShutdown("App::Shutdown");
        Crash::NotePhase(Crash::Phase::Shutdown);
        if (context->App.Shutdown) context->App.Shutdown();
        Crash::NotePhase(Crash::Phase::None);
        Runtime::NoteShutdown("context resources");
        Clipboard::Internal::Shutdown();
        if (context->Ui) UI::Internal::Destroy(context->Ui);
        Image::Internal::ReleaseOwnedBy(context);
        BindContext(nullptr);

        SArena_Release(context->FrameArena);
        SArena_Release(context->PermanentArena);
        if (!g_process->ShutdownBegun) g_process->Monitor.Stop();
        else Runtime::NoteShutdown("native host");
    }

    FrameOutput RunFrame(Context* context, const FrameInput& input)
    {
        S_FAIL_IF(EventQueue::IsClosing(context->Runtime.Events), S("Cannot run a frame during context shutdown"));
        const u64 frameStartTick = Time::GetHighResTicks();
        BindContext(context);
        CloseFrame(context);

        S_FAIL_IF(input.TimeUs < context->FrameTimeUs, S("Frame time must be monotonic"));
        context->FrameTimeUs = input.TimeUs;
        const u64 deltaUs = input.DeltaUs < c_maxFrameDeltaUs ? input.DeltaUs : c_maxFrameDeltaUs;
        context->FrameReasons = 0;
        context->FrameRequesterCount = 0;
        if (context->DeadlineUs <= input.TimeUs) context->DeadlineUs = 0;
        auto& decision = context->AttachDecision;
        if (decision.Pending.Id && input.TimeUs >= decision.ExpiresUs) decision = {};
        Tasks::Internal::Advance(context->Runtime.Events);

        const bool systemAppearanceChanged = context->Env.SystemDark != input.Environment.SystemDark;
        context->Env = input.Environment;
        UI::Internal::SetFrameState(context->Env, context->FrameTimeUs, (f32)deltaUs / 1000.0f);

        FrameOutput output = {};
        if (!context->Runtime.Headless)
        {
            S_FAIL_IF(!input.Target, S("A context with UI draws to a render target"));
            UI::Internal::PrepareFrame(systemAppearanceChanged);
            const auto background = WindowBackground(input, context->Runtime.Window.IsValid());
            Renderer::BeginFrame(input.Target, context->Env.Viewport, context->Env.Scale, background);
            UI::Internal::BeginFrame(context->Env.Viewport, context->Env.Scale, context->Env.DoubleClickTimeMs);
        }

        Crash::NoteFrame(SCurrentThreadId(), context->Runtime.Headless ? ++context->HeadlessFrame : UI::GetCurrentFrame());
        Crash::NotePhase(Crash::Phase::Dispatch);
        Dispatch(context);
        const bool canceled = context->ShutdownRequested;
        if (!canceled)
        {
            if (!context->Runtime.Headless) UI::Internal::ResolveKeyEvents();
            Crash::NotePhase(Crash::Phase::Begin);
            if (context->App.Begin) context->App.Begin();
        }
        if (canceled || context->Runtime.Headless)
        {
            Crash::NotePhase(Crash::Phase::None);
            if (!context->Runtime.Headless)
            {
                Renderer::CancelFrame();
                UI::Theme::Internal::EndFrame();
                UI::Internal::EndFrameData();
            }
            SArena_Reset(context->FrameArena);
            return FinishOutput(context, output);
        }

        const u64 buildStartTick = Time::GetHighResTicks();
        Crash::NotePhase(Crash::Phase::Build);
        Icons::Internal::BeginFrame();
        UI::Internal::Build();
        context->App.Build();
        UI::Internal::CheckBalanced(S("App::Build"));
        DebugOverlay::Build(context->Overlay);
        const u64 buildEndTick = Time::GetHighResTicks();
        UI::Internal::EndFrame();
        if (!Renderer::EndFrame(input.Token)) context->FrameReasons |= UI::FrameReason::Window;

        Crash::NotePhase(Crash::Phase::End);
        if (context->App.End) context->App.End();
        output.Appearance = { UI::Settings::IsEffectiveThemeDark(), UI::Settings::GetWindowMaterial() };
        UI::Theme::Internal::EndFrame();
        if (Icons::Internal::EndFrame()) UI::RequestNextFrame(UI::FrameReason::Layout);
        Crash::NotePhase(Crash::Phase::None);
        DebugOverlay::RecordFrame(context->Overlay, frameStartTick);
        context->FrameOpen = true;
        if (Perf::IsEnabled()) RecordPerf(context, frameStartTick, buildEndTick - buildStartTick);

        output.Frame = UI::GetCurrentFrame();
        output.Cursor = UI::Internal::GetFrameCursor();
        output.AppBar = UI::Internal::GetAppBarLayout();
        const UI::Internal::DropAnswer drop = UI::Internal::GetDropAnswer();
        output.DropAcceptedKinds = drop.AcceptedKinds;
        output.DropEventsRead = drop.EventsRead;
        return FinishOutput(context, output);
    }

    void RequestShutdown()
    {
        auto* context = Current();
        context->ShutdownRequested = true;
        context->AttachDecision = {};
    }

    void SetAppData(void* data) { Current()->AppData = data; }

    void* GetAppData() { return Current()->AppData; }

    void* GetNativeWindowHandle() { return Current()->Runtime.Window.Value; }

    namespace
    {
        constexpr u64 c_startTimeUs = 1000000;
    }

    enum class HostMode : u8 { Offscreen, Window, Headless };

    struct Instance
    {
        SArena* Arena = nullptr;
        EventQueue::Queue* Events = nullptr;
        Renderer::Target* Target = nullptr;
        Host::Context* Context = nullptr;
        UI::Environment Environment = {};
        Windowing::BackdropState FrameBackdrop = {};
        FrameOutput Last = {};
        std::atomic<u64> TimeUs = 0;

        HostMode Mode = HostMode::Offscreen;
        Windowing::Handle Window = {};
        const Config* App = nullptr;
        const SChar* AppDataDirectory = nullptr;
        SEvent Wake = {};
        bool Shown = false;
        WindowHooks Hooks = {};

        SEvent* OffscreenWake = nullptr;
        Size32 Size = {};
        i64 ClockBaseMs = 0;
    };

    namespace
    {
        Instance* Offscreen(Instance* instance)
        {
            S_FAIL_IF(instance->Mode != HostMode::Offscreen, S("Only an offscreen host accepts a virtual environment"));
            return instance;
        }

        i64 LocalMs(const Instance* instance) { return instance->ClockBaseMs + (i64)((instance->TimeUs - c_startTimeUs) / 1000); }

        void PublishClock(const Instance* instance) { Time::Internal::SetLocalClock(LocalMs(instance)); }

        u64 OffscreenClock(void* userData) { return ((Instance*)userData)->TimeUs; }

        void WakeOffscreen(void* userData) { SEventSignal(((Instance*)userData)->OffscreenWake); }

        Size32 Physical(Size32 size, f32 scale) { return { (u32)(size.Width * scale + 0.5f), (u32)(size.Height * scale + 0.5f) }; }

        void RunWindowCommand(void* userData, UI::WindowCommand command)
        {
            Instance* instance = (Instance*)userData;
            if (instance->Mode == HostMode::Offscreen)
            {
                if (command == UI::WindowCommand::Close) RequestClose();
                else if (command == UI::WindowCommand::ToggleMaximize) instance->Environment.Maximized = !instance->Environment.Maximized;
                return;
            }
            switch (command)
            {
            case UI::WindowCommand::Minimize:
                Windowing::Minimize(instance->Window);
                break;
            case UI::WindowCommand::ToggleMaximize:
                Windowing::ToggleMaximize(instance->Window, Windowing::IsMaximized(instance->Window));
                break;
            case UI::WindowCommand::Close:
                Windowing::Close(instance->Window);
                break;
            }
        }

        UI::Environment ReadWindowEnvironment(const Instance* instance, const Windowing::FrameMetrics& metrics)
        {
            UI::Environment environment = {};
            environment.Viewport = metrics.ClientSize;
            environment.Scale = metrics.Scale;
            environment.AppBar = metrics.AppBar;
            environment.WindowMaterial = metrics.Backdrop.ForFrame();
            environment.DoubleClickTimeMs = Input::GetDoubleClickTimeMs();
            environment.DragThreshold = Input::GetDragThreshold();
            environment.SystemDark = Windowing::IsSystemThemeDark();
            environment.ReducedMotion = Windowing::IsReducedMotion();
            environment.Maximized = Windowing::IsMaximized(instance->Window);
            return environment;
        }

        void PresentWindow(Instance* instance, Windowing::Appearance previous)
        {
            FrameOutput& last = instance->Last;
            Windowing::SetCursor(last.Cursor);
            Windowing::SetDropAccepted(last.DropAcceptedKinds, last.DropEventsRead);
            Windowing::SetAppBarLayout(last.AppBar);
            if (!instance->Shown || last.Appearance != previous) Windowing::SetAppearance(last.Appearance);
            if (last.Appearance.Dark != previous.Dark) last.Reasons |= UI::FrameReason::Window;
            if (!instance->Shown)
            {
                instance->Shown = true;
                Windowing::ShowAndFocus(instance->Window);
                Log::Internal::FlushDeferred();
            }
            Desktop::Internal::PresentNext();
        }

        Host::Context* CreateInstanceContext(Instance* instance, const Config* app, const SChar* appDataDirectory, const AppServices& hooks = {})
        {
            ContextDesc context = {};
            context.App = app;
            context.Hooks = hooks;
            context.AppDataDirectory = appDataDirectory;
            context.Events = instance->Events;
            context.Window = instance->Window;
            context.Headless = instance->Mode == HostMode::Headless;
            if (!context.Headless) context.Services = { instance, RunWindowCommand };
            context.Environment = instance->Environment;
            return CreateContext(context);
        }

        Instance* StartLiveHost(const Config& config, HostMode mode)
        {
            const bool graphics = mode == HostMode::Window;
            SArena* arena = SArena_Create({ .Name = graphics ? "window host" : "headless host" });
            Instance* instance = SArena_Push<Instance>(arena);
            instance->Mode = mode;
            instance->Arena = arena;
            instance->App = &config;
            instance->Last.Reasons = UI::FrameReason::Window;
            auto* path = SArena_PushArrayRaw<SChar>(arena, FileSystem::MaxPathLength);
            const bool resolved = ResolveAppDataDirectory(config.AppName, config.AppDataDirectory, path, FileSystem::MaxPathLength);
            S_FAIL_IF(config.AppDataDirectory && !resolved, S("Could not use the configured app data directory"));
            instance->AppDataDirectory = resolved ? path : nullptr;
            InitializeProcess({ config.AppName, config.LogName, instance->AppDataDirectory, graphics });
            instance->Events = EventQueue::Create(arena, WakeEvent, &instance->Wake);
            return instance;
        }

        void StopLiveHost(Instance* instance)
        {
            ShutdownProcess();
            EventQueue::Destroy(instance->Events);
            SArena_Release(instance->Arena);
        }

        void RunLiveFrames(Instance* instance)
        {
            instance->Context = CreateInstanceContext(instance, instance->App, instance->AppDataDirectory);
            const WindowHooks& hooks = instance->Hooks;
            if (hooks.Started) hooks.Started(hooks.User, instance);
            while (!Step(instance, 0).ShutdownRequested)
            {
                if (hooks.Between) hooks.Between(hooks.User);
            }
            BeginProcessShutdown();
            if (hooks.Stopping) hooks.Stopping(hooks.User);
            DestroyContext(instance->Context);
            instance->Context = nullptr;
        }

        u64 AdvanceLiveClock(Instance* instance, u64 maxWaitUs)
        {
            const bool waited = WaitForFrame(&instance->Wake, instance->Last, maxWaitUs);
            const bool windowed = instance->Mode == HostMode::Window;
            if (windowed) Renderer::WaitForTarget(instance->Target);

            const u64 previous = instance->TimeUs;
            instance->TimeUs = NowUs();
            if (!previous) return 0;
            u64 elapsed = instance->TimeUs - previous;
            while (!windowed && elapsed < c_minHeadlessFrameIntervalUs)
            {
                SEventWaitFor(&instance->Wake, (u32)((c_minHeadlessFrameIntervalUs - elapsed + 999) / 1000));
                instance->TimeUs = NowUs();
                elapsed = instance->TimeUs - previous;
            }
            if (!waited) return elapsed;
            if (!windowed) return 0;
            return elapsed > c_wakeFrameDeltaUs ? c_wakeFrameDeltaUs : elapsed;
        }

        void RenderThreadMain(void* user)
        {
            Instance* instance = (Instance*)user;
            Crash::PrepareThread();
            instance->Window = Windowing::GetMainWindow();
            S_FAIL_IF(!instance->Window.IsValid(), S("The window host needs a native window"));
            instance->Target = Renderer::CreateTarget(instance->Window);
            instance->Environment = ReadWindowEnvironment(instance, Windowing::GetFrameMetrics());
            RunLiveFrames(instance);
            Renderer::DestroyTarget(instance->Target);
        }
    }

    Instance* CreateOffscreen(const OffscreenDesc& desc)
    {
        S_FAIL_IF(desc.Size.Width == 0 || desc.Size.Height == 0 || !(desc.Scale > 0), S("An offscreen host needs a size and scale"));
        SArena* arena = SArena_Create({ .Name = "offscreen host" });
        Instance* instance = SArena_Push<Instance>(arena);
        instance->Arena = arena;
        instance->TimeUs = c_startTimeUs;
        instance->OffscreenWake = desc.Wake;
        instance->Events = EventQueue::Create(arena,
            { .User = instance, .Clock = OffscreenClock, .Wake = desc.Wake ? WakeOffscreen : nullptr, .VirtualTime = true });
        instance->Target = Renderer::CreateTarget();
        instance->Size = desc.Size;
        instance->Environment.Viewport = Physical(desc.Size, desc.Scale);
        instance->Environment.Scale = desc.Scale;
        instance->Environment.SystemDark = desc.SystemDark;
        instance->Environment.ReducedMotion = desc.ReducedMotion;
        instance->Environment.Automated = true;
        instance->ClockBaseMs = Time::Internal::ToLocalMs(desc.Clock.Year ? desc.Clock : Time::Internal::GetSystemLocalDateTime());
        PublishClock(instance);

        if (desc.App) CreateApp(instance, desc.App, desc.AppDataDirectory, {});
        return instance;
    }

    void DestroyApp(Instance* instance, const void* unloadingModuleBase, u64 unloadingModuleSize)
    {
        if (!instance) return;
        if (instance->Context)
        {
            DestroyContext(instance->Context);
            instance->Context = nullptr;
        }
        if (instance->Events)
        {
            const uintptr_t base = (uintptr_t)unloadingModuleBase;
            if (base && unloadingModuleSize) UI::Internal::CheckOrphanStatePoolLeaks();
            EventQueue::Event event;
            while (EventQueue::Pop(instance->Events, &event))
            {
                const uintptr_t address = (uintptr_t)event.Fn;
                S_FAIL_IF(base && address >= base && address - base < unloadingModuleSize,
                    S("A queued EventQueue::Call points into the unloading hot-reload module. Stop and join background "
                      "threads in App::Shutdown() before returning."));
                Input::Internal::Drop::Release(event.Input.DropPayload);
            }
        }
        instance->Last = {};
    }

    void CreateApp(Instance* instance, const Config* app, const SChar* appDataDirectory, const AppServices& hooks)
    {
        S_FAIL_IF(!instance || !app, S("CreateApp needs a host and app config"));
        S_FAIL_IF(instance->Context != nullptr, S("DestroyApp must be called before CreateApp"));
        Offscreen(instance)->ClockBaseMs = LocalMs(instance);
        instance->TimeUs = c_startTimeUs;
        instance->Last = {};
        PublishClock(instance);

        instance->Context = CreateInstanceContext(instance, app, appDataDirectory, hooks);
        Log::Internal::FlushDeferred();
    }

    void Destroy(Instance* instance)
    {
        DestroyApp(Offscreen(instance));
        EventQueue::Destroy(instance->Events);
        Renderer::DestroyTarget(instance->Target);
        SArena_Release(instance->Arena);
        Time::Internal::ClearLocalClock();
    }

    void SetAppServices(Instance* instance, const AppServices& hooks)
    {
        auto* context = instance->Context;
        if (context->Driver != hooks.Driver)
        {
            context->HasDriverPosition = false;
            context->DriverPosition = {};
            context->SyntheticGestures = {};
        }
        context->Driver = hooks.Driver;
        Runtime::SetServices(context->Runtime, hooks.Runtime);
        EventQueue::Wake(context->Runtime.Events);
    }

    EventQueue::Queue* GetEvents(Instance* instance) { return instance->Events; }

    Host::Context* GetContext(Instance* instance) { return instance->Context; }

    void AdvanceClock(Instance* instance, u64 deltaUs)
    {
        Offscreen(instance)->TimeUs += deltaUs;
        PublishClock(instance);
    }

    const FrameOutput& Step(Instance* instance, u64 deltaUs)
    {
        if (instance->Last.ShutdownRequested) return instance->Last;
        FrameInput input = {};
        if (instance->Mode == HostMode::Offscreen)
        {
            AdvanceClock(instance, deltaUs);
            input.DeltaUs = deltaUs;
        }
        else input.DeltaUs = AdvanceLiveClock(instance, deltaUs);
        if (instance->Mode == HostMode::Window)
        {
            const auto metrics = Windowing::GetFrameMetrics();
            input.Token = metrics.Token;
            instance->FrameBackdrop = metrics.Backdrop;
            input.WindowPreset = instance->FrameBackdrop.PresetForFrame();
            instance->Environment = ReadWindowEnvironment(instance, metrics);
        }
        input.TimeUs = instance->TimeUs;
        input.Environment = instance->Environment;
        input.Target = instance->Target;
        const auto previousAppearance = instance->Last.Appearance;
        instance->Last = RunFrame(instance->Context, input);
        if (instance->Mode == HostMode::Window && !instance->Last.ShutdownRequested) PresentWindow(instance, previousAppearance);
        return instance->Last;
    }

    const FrameOutput& GetLastOutput(Instance* instance) { return instance->Last; }

    const UI::Environment& GetEnvironment(Instance* instance) { return instance->Environment; }

    Windowing::BackdropState GetFrameBackdrop(Instance* instance) { return instance->FrameBackdrop; }

    Image::Pixels ReadFrame(Instance* instance, Rect32 region, SArena* arena)
    {
        return Renderer::ReadTarget(instance->Target, region, arena);
    }

    void Resize(Instance* instance, Size32 size, f32 scale)
    {
        S_FAIL_IF(size.Width == 0 || size.Height == 0 || !(scale > 0), S("An offscreen host needs a size and scale"));
        Offscreen(instance)->Size = size;
        instance->Environment.Viewport = Physical(size, scale);
        instance->Environment.Scale = scale;
    }

    Size32 GetSize(Instance* instance) { return Offscreen(instance)->Size; }

    f32 GetScale(Instance* instance) { return instance->Environment.Scale; }

    void SetSystemDark(Instance* instance, bool dark) { Offscreen(instance)->Environment.SystemDark = dark; }

    void SetReducedMotion(Instance* instance, bool reduced) { Offscreen(instance)->Environment.ReducedMotion = reduced; }

    void SetClock(Instance* instance, const Time::DateTime& time)
    {
        Offscreen(instance)->ClockBaseMs = Time::Internal::ToLocalMs(time) - (i64)((instance->TimeUs - c_startTimeUs) / 1000);
        PublishClock(instance);
    }

    Time::DateTime GetClock(Instance* instance)
    {
        return instance->Mode == HostMode::Offscreen ? Time::Internal::FromLocalMs(LocalMs(instance)) : Time::GetLocalDateTime();
    }

    AutomationState GetAutomationState() { return ReadAutomation(Current()); }
    AutomationState GetAutomationState(Instance* instance, u64* actionWaitUs) { return ReadAutomation(instance->Context, actionWaitUs); }
    void SetAutomationPermissionMode(AutomationPermissionMode mode) { Current()->PermissionMode = mode; }

    const AutomationDecision& BeginAutomationRequest(Instance* instance, u64 processId, const SChar* executable)
    {
        auto* context = instance->Context;
        auto& decision = context->AttachDecision;
        decision = { .Allowed = context->PermissionMode == AutomationPermissionMode::Allow };
        if (context->PermissionMode == AutomationPermissionMode::AppPrompt)
        {
            decision.Pending = { ++context->NextRequestId, processId, executable };
            decision.ExpiresUs = EventQueue::Now(context->Runtime.Events) + c_automationRequestTimeoutUs;
            EventQueue::Wake(context->Runtime.Events);
        }
        return decision;
    }

    bool RespondToAutomationRequest(u64 requestId, bool allow)
    {
        auto* context = Current();
        auto& decision = context->AttachDecision;
        if (!requestId || decision.Pending.Id != requestId) return false;
        const bool timely = EventQueue::Now(context->Runtime.Events) < decision.ExpiresUs;
        decision = { .Allowed = timely && allow };
        EventQueue::Wake(context->Runtime.Events);
        return timely;
    }

    void SetAutomationActionDelay(u32 milliseconds) { Current()->AutomationActionDelayUs = (u64)milliseconds * 1000; }

    void NotifyAutomationAction(Instance* instance, const AutomationAction& action)
    {
        auto* context = instance->Context;
        if (!context->App.OnAutomationAction || !ReadAutomation(context).Authorized) return;
        if (g_current != context) BindContext(context);
        context->App.OnAutomationAction(action);
        if (!context->Driver->Acting()) EventQueue::Wake(context->Runtime.Events);
    }

    void RevokeAutomation()
    {
        auto* context = Current();
        ++context->AutomationGeneration;
        context->AttachDecision = {};
        EventQueue::Wake(context->Runtime.Events);
    }

    u64 AutomationGeneration(Instance* instance) { return instance->Context->AutomationGeneration; }

    int RunWindow(const Config& config) { return RunWindow(config, {}); }

    int RunWindow(const Config& config, const WindowHooks& hooks)
    {
        Instance* instance = StartLiveHost(config, HostMode::Window);
        instance->Hooks = hooks;
        Windowing::Initialize(instance->Arena);
        const Windowing::LaunchConfig launch = {
            .AppName = config.AppName,
            .AppIconResource = config.AppIconResource,
            .AppIconPng = config.AppIconPng,
            .AppIconPngSize = config.AppIconPngSize,
            .Events = EventQueue::Sink(instance->Events),
            .OnShutdownRequested = [](void*) { RequestClose(); },
            .OnTextRenderingChanged = [](void*)
            {
                Renderer::InvalidateTextRenderingParameters();
                UI::RequestNextFrame(UI::FrameReason::Window);
            },
        };
        const int result = Windowing::Run(launch, RenderThreadMain, instance);
        StopLiveHost(instance);
        return result;
    }

    int RunHeadless(const Config& config)
    {
        Instance* instance = StartLiveHost(config, HostMode::Headless);
        RunLiveFrames(instance);
        StopLiveHost(instance);
        return 0;
    }
}
