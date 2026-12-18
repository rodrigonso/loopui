#include "loopui/pch.h"
#include "loopui/host/host_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time_internal.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/http/http_internal.h"
#include "loopui/renderer/icons/icons_internal.h"
#include "loopui/renderer/image_internal.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/runtime/clipboard_internal.h"
#include "loopui/platform/logging/logger_internal.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/runtime/tasks_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/effects.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/ui_internal.h"

namespace Host
{
    namespace
    {
        constexpr u64 c_maxFrameDeltaUs = 100000;
        constexpr u64 c_minHeadlessFrameIntervalUs = 4000;
        constexpr u64 c_wakeFrameDeltaUs = 16667;
        constexpr u64 c_userQuietUs = 500000;
        constexpr u64 c_automationRequestTimeoutUs = 60000000;

        struct ProcessState
        {
            SArena* Arena = nullptr;
            bool Graphics = false;
            bool ShutdownBegun = false;
        };
        ProcessState* g_process = nullptr;

        struct SampleHistory
        {
            static constexpr u32 Capacity = 120;

            f32 Values[Capacity] = {};
            u32 NextIndex = 0;
            u32 Count = 0;
        };

        struct DebugOverlayState
        {
            UI::Input::ActionHandle Toggle = {};
            bool Shown = false;
            SampleHistory FrameTimes = {};
            SampleHistory WorkTimes = {};
            SampleHistory GpuTimes = {};
            u64 LastFrameTick = 0;
        };

        void RecordSample(SampleHistory& history, f32 value)
        {
            history.Values[history.NextIndex] = value;
            history.NextIndex = (history.NextIndex + 1) % SampleHistory::Capacity;
            if (history.Count < SampleHistory::Capacity) history.Count++;
        }

        f32 Average(const SampleHistory& history)
        {
            if (history.Count == 0) return 0.0f;
            f32 sum = 0.0f;
            for (u32 i = 0; i < history.Count; i++) sum += history.Values[i];
            return sum / (f32)history.Count;
        }

        void InitDebugOverlay(DebugOverlayState* state)
        {
            *state = {};
            state->Toggle = UI::Input::RegisterAction(S("runtime.toggleDebugOverlay"),
                UI::Input::ActionOptions{}
                    .Label(S("Toggle debug overlay"))
                    .Description(S("Show or hide LoopUI runtime diagnostics"))
                    .Default(::Input::PrimaryChord(::Input::Keys::Character(u'`'), ::Input::Modifier::Alt)));
        }

        void BuildDebugOverlay(DebugOverlayState* state)
        {
            if (UI::Input::Use(state->Toggle))
            {
                state->Shown = !state->Shown;
                Renderer::SetGpuTimingEnabled(state->Shown);
                state->FrameTimes = {};
                state->WorkTimes = {};
                state->GpuTimes = {};
                state->LastFrameTick = 0;
            }
            if (!state->Shown) return;

            SArena* frame = UI::GetArena();

            const f32 averageMs = Average(state->FrameTimes);
            const f32 fps = averageMs > 0.0f ? 1000.0f / averageMs : 0.0f;

            auto IdText = [frame](UI::ElementID id) -> const SChar*
            {
                if (!id.IsValid()) return S("(none)");
                if (const SChar* name = UI::GetElementIDText(id)) return name;

                constexpr u32 capacity = 24;
                SChar* text = SArena_PushArrayRaw<SChar>(frame, capacity);
                SStr_Format(text, capacity, S("0x%llX"), (unsigned long long)id.Value);
                return text;
            };

            auto KeyboardFocusStateName = [](UI::KeyboardFocusState focusState) -> const SChar*
            {
                switch (focusState)
                {
                case UI::KeyboardFocusState::Hot:
                    return S("Hot");
                case UI::KeyboardFocusState::Active:
                    return S("Active");
                default:
                    return S("None");
                }
            };

            const UI::PhaseTimings phases = UI::GetPhaseTimings();

            SChar fpsLine[64], workLine[64], gpuLine[64], layoutLine[96], hotLine[128], activeLine[128], focusLine[128], poolLine[64];
            SStr_Format(fpsLine, S("FPS: %.0f  (%.1fms)"), fps, averageMs);
            SStr_Format(workLine, S("CPU: %.2fms"), Average(state->WorkTimes));
            SStr_Format(gpuLine, S("GPU: %.2fms"), Average(state->GpuTimes));
            SStr_Format(layoutLine, S("Measure %.2f  Arrange %.2f  Render %.2f  (ms)"), phases.MeasureMs, phases.ArrangeMs, phases.RenderMs);
            SStr_Format(hotLine, S("Hot: %s"), IdText(UI::GetHotID()));
            SStr_Format(activeLine, S("Active: %s"), IdText(UI::GetActiveID()));
            UI::KeyboardFocusInfo keyboardFocus = UI::GetKeyboardFocus();
            SStr_Format(focusLine, S("Keyboard: %s (%s)"), IdText(keyboardFocus.TargetID), KeyboardFocusStateName(keyboardFocus.State));
            SStr_Format(poolLine, S("Pool: %u / %u"), UI::GetElementPoolCount(), UI::GetElementPoolCapacity());

            Color overlayBg = Color(0, 0, 0, 180);
            Color textColor = Color(220, 220, 220, 255);

            UI::BeginFloatingLayer(UI::Layer::Debug);
            {
                UI::BeginContainer(S("__debug_overlay"), UI::ElementOptions{}
                                                             .Padding(UI::Padding(UI::Sp(8)))
                                                             .Width(UI::SizeFit())
                                                             .Height(UI::SizeFit())
                                                             .Gap(2)
                                                             .Position(UI::Position::Absolute)
                                                             .Inset(UI::Inset(8, 8, UI::InsetAuto, UI::InsetAuto))
                                                             .BackgroundColor(overlayBg));
                {
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                    auto Line = [&](const SChar* id, const SChar* text, u16 fontSize = 11)
                    {
                        const u32 length = (u32)SStr_Length(text);
                        UI::Text(id, SString_Make(frame, length + 1, text, length),
                            UI::TextOptions{}.FontColor(textColor).FontSize(fontSize));
                    };
                    Line(S("fps"), fpsLine, 14);
                    Line(S("work"), workLine);
                    Line(S("gpu"), gpuLine);
                    Line(S("layout"), layoutLine);
                    Line(S("hot"), hotLine);
                    Line(S("active"), activeLine);
                    Line(S("focus"), focusLine);
                    Line(S("pool"), poolLine);
                }
                UI::EndContainer();
            }
            UI::EndFloatingLayer();
        }

        void RecordDebugOverlayFrame(DebugOverlayState* state, u64 frameStartTick)
        {
            if (!state->Shown) return;
            const u64 now = Time::GetHighResTicks();
            const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
            if (state->LastFrameTick != 0) RecordSample(state->FrameTimes, (f32)((f64)(now - state->LastFrameTick) * ticksToMs));
            state->LastFrameTick = now;

            const Renderer::FrameTimings timings = Renderer::GetFrameTimings();
            const f32 workMs = (f32)((f64)(now - frameStartTick) * ticksToMs) - timings.WaitMs;
            RecordSample(state->WorkTimes, workMs > 0.0f ? workMs : 0.0f);
            if (timings.GpuMs > 0.0f) RecordSample(state->GpuTimes, timings.GpuMs);
        }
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
            UI::Internal::ShutdownProcess();
            Renderer::Shutdown();
        }
        Tasks::Shutdown();
        Image::Shutdown();
        Log::Shutdown();
        SArena* arena = g_process->Arena;
        g_process = nullptr;
        SArena_Release(arena);
    }

    struct Gestures
    {
        u32 Buttons = 0;
        u32 Contacts = 0;
        u32 Keys = 0;
        bool Scrolling = false;
        bool Magnifying = false;
        bool Dropping = false;

        bool Held() const { return Buttons || Contacts || Keys || Scrolling || Magnifying || Dropping; }
        // Passive pointer motion is not an interaction.
        bool Track(const Input::Event& event);
    };

    bool Gestures::Track(const Input::Event& event)
    {
        using Input::EventKind;
        using Input::KeyPhase;
        using Input::GesturePhase;
        switch (event.Kind)
        {
        case EventKind::None: return false;
        case EventKind::MouseMove: return Buttons != 0;
        case EventKind::PointerDown: Buttons |= 1u << (u8)event.PointerButton; break;
        case EventKind::PointerUp: Buttons &= ~(1u << (u8)event.PointerButton); break;
        case EventKind::TouchDown: ++Contacts; break;
        case EventKind::TouchUp:
        case EventKind::TouchCancel: if (Contacts) --Contacts; break;
        case EventKind::Key:
            if (event.KeyPhase == KeyPhase::Press) ++Keys;
            else if (event.KeyPhase == KeyPhase::Release && Keys) --Keys;
            break;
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
        case EventKind::InputReset: *this = {}; break;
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
        Desktop::Internal::Context DesktopState = {};
        Clipboard::Internal::Context ClipboardState = {};
        AppServices Hooks = {};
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
        DebugOverlayState Overlay = {};
        void* AppData = nullptr;

        UI::Environment Env = {};
        u64 FrameTimeUs = 0;
        u64 FrameDeltaUs = 0;
        bool HasFrameTime = false;
        u32 FrameReasons = 0;
        FrameRequester FrameRequesters[FrameOutput::MaxRequesters] = {};
        u32 FrameRequesterCount = 0;
        u64 DeadlineUs = 0;
        bool HasDeadline = false;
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
        Context* g_current = nullptr;

        Context* Current()
        {
            S_FAIL_IF(!g_current, S("No host context is current"));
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

        void RequestClose()
        {
            if (Current()->App.CloseRequested) Current()->App.CloseRequested();
            else RequestShutdown();
        }

        u64 NowUs() { return Time::GetTickCountUs(); }

        AutomationState ReadAutomation(const Context* context, u64* actionWaitUs = nullptr)
        {
            if (actionWaitUs) *actionWaitUs = 0;
            const auto* driver = context->Hooks.Driver;
            const u64 now = driver ? EventQueue::Now(context->Events) : 0;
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
            const auto* driver = context->Hooks.Driver;
            const bool acting = driver && driver->Acting();
            if (context->Headless || (evt.Automated && acting && driver->NeedsObservation(context->InputRevision)))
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

            if (context->NativeGestures.Track(input))
            {
                ++context->InputRevision;
                context->UserQuietAtUs = EventQueue::Now(context->Events) + c_userQuietUs;
                if (context->SyntheticGestures.Held())
                {
                    // Cancel before routing the user's event. A synthetic release could click or drop.
                    if (kind != EventKind::InputReset)
                        UI::Internal::PushEvent({ .Kind = EventKind::InputReset, .TimestampUs = input.TimestampUs });
                    context->SyntheticGestures = {};
                }
            }
            if (kind == EventKind::MouseMove)
            {
                context->NativePosition = input.Position;
                // Passive motion must not redirect a synthetic press or drag.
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
            Desktop::Internal::Dispatch();
            EventQueue::Event evt;
            while (EventQueue::Pop(context->Events, &evt))
            {
                if (evt.Fn) evt.Fn(evt.Data);
                else Deliver(context, evt);
            }
        }

        Renderer::FrameBackground WindowBackground(const FrameInput& input, bool windowed)
        {
            const auto preset = windowed ? input.BackdropPreset : UI::Settings::GetWindowBackdrop();
            const Color background = UI::Theme::GetColor(UI::Theme::ColorToken::Background);
            if (preset == UI::WindowBackdrop::Solid) return { background };

            const auto style = UI::Effects::GetWindowBackdropPreset(preset);
            if (input.Environment.Backdrop == UI::WindowBackdrop::Solid) return { style.FallbackColor.Or(background) };
            return { style.TintColor.Or(background).WithOpacity(style.ResolvedTintOpacity(preset)), Renderer::AlphaMode::Premultiplied };
        }

        FrameOutput FinishOutput(Context* context, FrameOutput output)
        {
            output.Reasons = context->FrameReasons;
            output.RequesterCount = context->FrameRequesterCount;
            for (u32 i = 0; i < context->FrameRequesterCount; ++i) output.Requesters[i] = context->FrameRequesters[i];
            output.WakeAtUs = context->HasDeadline ? context->DeadlineUs : 0;
            output.InputRevision = context->InputRevision;
            const auto wakeAt = [&](u64 timeUs)
            {
                if (timeUs > context->FrameTimeUs && (!output.WakeAtUs || timeUs < output.WakeAtUs)) output.WakeAtUs = timeUs;
            };
            wakeAt(context->AttachDecision.ExpiresUs);
            if (const auto* driver = context->Hooks.Driver)
            {
                // Refresh an otherwise idle window when a time-based driver state changes.
                wakeAt(driver->ExpiresUs);
                if (!context->NativeGestures.Held() && context->UserQuietAtUs < driver->ExpiresUs) wakeAt(context->UserQuietAtUs);
            }
            output.ShutdownRequested = context->ShutdownRequested;
            if (!context->DesktopState.Window.IsValid() && context->DesktopState.First) output.Reasons |= UI::FrameReason::Input;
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

        u64 Clock(void*) { return NowUs(); }

        void WakeEvent(void* user) { SEventSignal((SEvent*)user); }

        bool WaitForFrame(SEvent* wake, const FrameOutput& last, u64 maxWaitUs = 0)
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

        const SChar* ResolveConfiguredAppDataDirectory(const Config& config, SChar* buffer, u32 capacity)
        {
            const bool resolved = ResolveAppDataDirectory(config.AppName, config.AppDataDirectory, buffer, capacity);
            S_FAIL_IF(config.AppDataDirectory && !resolved, S("Could not use the configured app data directory"));
            return resolved ? buffer : nullptr;
        }

        struct HeadlessHost
        {
            SChar AppDataDirectoryPath[FileSystem::MaxPathLength] = {};
            SEvent Wake = {};
        };
    }

    void BindContext(Context* context)
    {
        if (g_current != context) FileSystem::Internal::Bind(context ? context->Hooks.Files : FileSystem::Internal::Hooks{});
        g_current = context;
        Desktop::Internal::Bind(context ? &context->DesktopState : nullptr);
        Http::Internal::Bind(context ? EventQueue::Target(context->Events) : Dispatch::Target{}, context ? &context->Hooks.Http : nullptr);
        Clipboard::Internal::Bind(context && !context->Headless ? &context->ClipboardState : nullptr);
        EventQueue::Bind(context ? context->Events : nullptr);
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

        // One of each per context, holding the app's data at its scale: reserved generously, once.
        SArena* permanentArena = SArena_Create({ .Name = "permanent", .Reserve = 16ULL << 30 });
        Context* context = SArena_Push<Context>(permanentArena);
        context->PermanentArena = permanentArena;
        // Kept to the recent peak; debug builds guard it, so memory kept past a frame faults.
        context->FrameArena = SArena_Create({ .Name = "frame", .Reserve = 16ULL << 30, .Trim = SArenaTrim::Adaptive, .RetainFloor = 256 * 1024,
            .TrimMinimum = 1024 * 1024, .GuardResets = Host::Internal::c_frameMemory });
        context->App = *desc.App;
        context->HostServices = desc.Services;
        context->Hooks = desc.Hooks;
        context->DesktopState = { desc.Services.Window, EventQueue::Target(desc.Events) };
        context->DesktopState.Respond = desc.Hooks.Desktop;
        context->DesktopState.User = desc.Hooks.DesktopUser;
        context->ClipboardState.Window = desc.Services.Window.Value;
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
            .RequestNextFrame =
                [](void* user, u32 reason)
                {
                    Context* ctx = (Context*)user;
                    ctx->FrameReasons |= reason;
                    const UI::ElementID elementId = ctx->Ui ? UI::Internal::CurrentFrameElementID() : UI::ElementID{};
                    for (u32 i = 0; i < ctx->FrameRequesterCount; ++i)
                    {
                        if (ctx->FrameRequesters[i].ElementID == elementId)
                        {
                            ctx->FrameRequesters[i].Reasons |= reason;
                            return;
                        }
                    }
                    if (ctx->FrameRequesterCount < FrameOutput::MaxRequesters)
                        ctx->FrameRequesters[ctx->FrameRequesterCount++] = { elementId, reason };
                },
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
            .SaveSettings = Settings::Internal::SaveSections,
            .RequestSaveSettings = Settings::RequestSaveAfterInitialization,
        };
        if (context->Headless)
        {
            context->Frame = UI::Internal::CreateFrameState(arena, context->Env, callbacks);
            UI::Internal::BindFrameState(context->Frame);
        }
        else
        {
            context->Ui = UI::Internal::Create(arena, context->FrameArena, context->Env, callbacks);
            Settings::RegisterSection({ S("config"), UI::Settings::Internal::LoadConfig, UI::Settings::Internal::SaveConfig, nullptr });
            Settings::RegisterSection({ S("hotkeys"), UI::Input::Internal::LoadBindings, UI::Input::Internal::SaveBindings, nullptr });
            InitDebugOverlay(&context->Overlay);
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
        CloseFrame(context);
        Settings::Internal::Shutdown();
        Tasks::Internal::ReleaseQueue(context->Events);
        Http::Internal::ReleaseTarget(EventQueue::Target(context->Events));
        Desktop::Internal::Shutdown();
        Crash::NotePhase(Crash::Phase::Shutdown);
        if (context->App.Shutdown) context->App.Shutdown();
        Crash::NotePhase(Crash::Phase::None);
        Tasks::Internal::ReleaseQueue(context->Events);
        Http::Internal::ReleaseTarget(EventQueue::Target(context->Events));
        Clipboard::Internal::Shutdown();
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
        context->FrameRequesterCount = 0;
        if (context->HasDeadline && context->DeadlineUs <= input.TimeUs) context->HasDeadline = false;
        auto& decision = context->AttachDecision;
        if (decision.Pending.Id && input.TimeUs >= decision.ExpiresUs) decision = {};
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
        UI::Internal::PrepareFrame(systemAppearanceChanged);
        const auto background = WindowBackground(input, context->HostServices.Window.IsValid());
        Renderer::BeginFrame(input.Target, context->Env.Viewport, context->Env.Scale, background);
        UI::Internal::BeginFrame(context->Env.Viewport, context->Env.Scale, context->Env.DoubleClickTimeMs);

        Crash::NoteFrame(SCurrentThreadId(), UI::GetCurrentFrame());
        Crash::NotePhase(Crash::Phase::Dispatch);
        Dispatch(context);
        if (context->ShutdownRequested)
        {
            Crash::NotePhase(Crash::Phase::None);
            Renderer::CancelFrame();
            UI::Theme::Internal::EndFrame();
            UI::Internal::EndFrameData();
            ResetFrameArena(context);
            return FinishOutput(context, output);
        }

        UI::Internal::ResolveKeyEvents();
        Crash::NotePhase(Crash::Phase::Begin);
        if (context->App.Begin) context->App.Begin();
        const u64 buildStartTick = Time::GetHighResTicks();
        Crash::NotePhase(Crash::Phase::Build);
        Icons::Internal::BeginFrame();
        UI::Internal::Build();
        context->App.Build();
        UI::Internal::CheckBalanced(S("App::Build"));
        BuildDebugOverlay(&context->Overlay);
        const u64 buildEndTick = Time::GetHighResTicks();
        UI::Internal::EndFrame();
        if (!Renderer::EndFrame(input.Token)) context->FrameReasons |= UI::FrameReason::Window;

        Crash::NotePhase(Crash::Phase::End);
        if (context->App.End) context->App.End();
        output.Appearance = { UI::Settings::IsEffectiveThemeDark(), UI::Settings::GetWindowBackdrop() };
        UI::Theme::Internal::EndFrame();
        if (Icons::Internal::EndFrame()) UI::RequestNextFrame(UI::FrameReason::Layout);
        Crash::NotePhase(Crash::Phase::None);
        RecordDebugOverlayFrame(&context->Overlay, frameStartTick);
        context->FrameOpen = true;
        if (Perf::IsEnabled()) RecordPerf(context, frameStartTick, buildEndTick - buildStartTick);

        output.Frame = UI::GetCurrentFrame();
        output.Cursor = UI::Internal::GetFrameCursor();
        output.DragAreas = UI::Internal::GetDragAreas(&output.DragAreaCount);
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

    void* GetNativeWindowHandle() { return Current()->HostServices.Window.Value; }

    namespace
    {
        constexpr u64 c_startTimeUs = 1000000;
    }

    struct Instance
    {
        SArena* Arena = nullptr;
        EventQueue::Queue* Events = nullptr;
        Renderer::Target* Target = nullptr;
        Host::Context* Context = nullptr;
        UI::Environment Environment = {};
        Windowing::BackdropState FrameBackdrop = {};
        FrameOutput Last = {};
        u64 TimeUs = 0;

        bool Windowed = false;
        Windowing::Handle Window = {};
        const Config* App = nullptr;
        SChar AppDataDirectoryPath[FileSystem::MaxPathLength] = {};
        const SChar* AppDataDirectory = nullptr;
        SEvent Wake = {};
        bool Shown = false;
        WindowHooks Hooks = {};

        Size32 Size = {};
        // The local time, in Time::Internal::ToLocalMs's milliseconds, when TimeUs was c_startTimeUs.
        i64 ClockBaseMs = 0;
    };

    namespace
    {
        Instance* Offscreen(Instance* instance)
        {
            S_FAIL_IF(instance->Windowed, S("A window host takes its size, settings, clock and pixels from the OS"));
            return instance;
        }

        i64 LocalMs(const Instance* instance) { return instance->ClockBaseMs + (i64)((instance->TimeUs - c_startTimeUs) / 1000); }

        void PublishClock(const Instance* instance) { Time::Internal::SetLocalClock(LocalMs(instance)); }

        u64 OffscreenClock(void* userData) { return ((Instance*)userData)->TimeUs; }

        void OffscreenWake(void*) {}

        Size32 Physical(Size32 size, f32 scale) { return { (u32)(size.Width * scale + 0.5f), (u32)(size.Height * scale + 0.5f) }; }

        void RunWindowCommand(void* userData, UI::WindowCommand command)
        {
            Instance* instance = (Instance*)userData;
            if (!instance->Windowed)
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
            environment.Backdrop = metrics.Backdrop.ForFrame();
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
            Windowing::SetAppBarDragAreas(last.DragAreas, last.DragAreaCount);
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
            context.Services = { instance, RunWindowCommand, instance->Window };
            context.Environment = instance->Environment;
            return CreateContext(context);
        }

        void RenderThreadMain(void* user)
        {
            Instance* instance = (Instance*)user;
            Crash::PrepareThread();
            instance->Window = Windowing::GetMainWindow();
            S_FAIL_IF(!instance->Window.IsValid(), S("The window host needs a native window"));
            instance->Target = Renderer::CreateTarget(instance->Window);
            instance->Environment = ReadWindowEnvironment(instance, Windowing::GetFrameMetrics());
            instance->Context = CreateInstanceContext(instance, instance->App, instance->AppDataDirectory);
            const WindowHooks& hooks = instance->Hooks;
            if (hooks.Started) hooks.Started(hooks.User, instance);

            while (!Step(instance, 0).ShutdownRequested)
            {
                if (hooks.Between) hooks.Between(hooks.User);
            }

            if (hooks.Stopping) hooks.Stopping(hooks.User);
            BeginProcessShutdown();
            DestroyContext(instance->Context);
            Renderer::DestroyTarget(instance->Target);
            Windowing::Destroy(instance->Window);
        }
    }

    Instance* CreateOffscreen(const OffscreenDesc& desc)
    {
        S_FAIL_IF(desc.Size.Width == 0 || desc.Size.Height == 0 || !(desc.Scale > 0), S("An offscreen host needs a size and scale"));
        SArena* arena = SArena_Create({ .Name = "offscreen host" });
        Instance* instance = SArena_Push<Instance>(arena);
        instance->Arena = arena;
        instance->TimeUs = c_startTimeUs;
        instance->Events = EventQueue::Create(
            arena, { .User = instance, .Clock = OffscreenClock, .Wake = OffscreenWake, .VirtualTime = true });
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
        Offscreen(instance)->TimeUs = c_startTimeUs;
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

    void SetDesktopResponder(Instance* instance, Desktop::Internal::Responder respond, void* user)
    {
        instance->Context->DesktopState.Respond = respond;
        instance->Context->DesktopState.User = user;
    }

    void SetAppServices(Instance* instance, const AppServices& hooks)
    {
        auto* context = instance->Context;
        if (context->Hooks.Driver != hooks.Driver)
        {
            context->HasDriverPosition = false;
            context->DriverPosition = {};
            context->SyntheticGestures = {};
        }
        context->Hooks = hooks;
        if (g_current == context) FileSystem::Internal::Bind(hooks.Files);
        EventQueue::Wake(context->Events);
    }

    EventQueue::Queue* GetEvents(Instance* instance) { return instance->Events; }

    Host::Context* GetContext(Instance* instance) { return instance->Context; }

    const FrameOutput& Step(Instance* instance, u64 deltaUs)
    {
        if (instance->Last.ShutdownRequested) return instance->Last;
        FrameInput input = {};
        if (instance->Windowed)
        {
            const bool waited = WaitForFrame(&instance->Wake, instance->Last, deltaUs);
            Renderer::WaitForTarget(instance->Target);
            const u64 now = NowUs();
            const u64 elapsedUs = instance->TimeUs && now > instance->TimeUs ? now - instance->TimeUs : 0;
            input.DeltaUs = waited && elapsedUs > c_wakeFrameDeltaUs ? c_wakeFrameDeltaUs : elapsedUs;
            instance->TimeUs = now;
            const auto metrics = Windowing::GetFrameMetrics();
            input.Token = metrics.Token;
            instance->FrameBackdrop = metrics.Backdrop;
            input.BackdropPreset = instance->FrameBackdrop.PresetForFrame();
            instance->Environment = ReadWindowEnvironment(instance, metrics);
        }
        else
        {
            instance->TimeUs += deltaUs;
            PublishClock(instance);
            input.DeltaUs = deltaUs;
        }
        input.TimeUs = instance->TimeUs;
        input.Environment = instance->Environment;
        input.Target = instance->Target;
        const auto previousAppearance = instance->Last.Appearance;
        instance->Last = RunFrame(instance->Context, input);
        if (instance->Windowed && !instance->Last.ShutdownRequested) PresentWindow(instance, previousAppearance);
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
        return instance->Windowed ? Time::GetLocalDateTime() : Time::Internal::FromLocalMs(LocalMs(instance));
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
            decision.ExpiresUs = EventQueue::Now(context->Events) + c_automationRequestTimeoutUs;
            EventQueue::Wake(context->Events);
        }
        return decision;
    }

    bool RespondToAutomationRequest(u64 requestId, bool allow)
    {
        auto* context = Current();
        auto& decision = context->AttachDecision;
        if (!requestId || decision.Pending.Id != requestId) return false;
        const bool timely = EventQueue::Now(context->Events) < decision.ExpiresUs;
        decision = { .Allowed = timely && allow };
        EventQueue::Wake(context->Events);
        return timely;
    }

    void SetAutomationActionDelay(u32 milliseconds) { Current()->AutomationActionDelayUs = (u64)milliseconds * 1000; }

    void NotifyAutomationAction(Instance* instance, const AutomationAction& action)
    {
        auto* context = instance->Context;
        if (!context->App.OnAutomationAction || !ReadAutomation(context).Authorized) return;
        if (g_current != context) BindContext(context);
        context->App.OnAutomationAction(action);
        if (!context->Hooks.Driver->Acting()) EventQueue::Wake(context->Events);
    }

    void RevokeAutomation()
    {
        auto* context = Current();
        ++context->AutomationGeneration;
        context->AttachDecision = {};
        EventQueue::Wake(context->Events);
    }

    u64 AutomationGeneration(Instance* instance) { return instance->Context->AutomationGeneration; }

    int RunWindow(const Config& config) { return RunWindow(config, {}); }

    int RunWindow(const Config& config, const WindowHooks& hooks)
    {
        SArena* arena = SArena_Create({ .Name = "window host" });
        Instance* instance = SArena_Push<Instance>(arena);
        instance->Arena = arena;
        instance->Hooks = hooks;
        instance->Windowed = true;
        instance->Last.Reasons = UI::FrameReason::Window;
        instance->App = &config;
        instance->AppDataDirectory = ResolveConfiguredAppDataDirectory(config, instance->AppDataDirectoryPath, FileSystem::MaxPathLength);

        InitializeProcess({ config.AppName, config.LogName, instance->AppDataDirectory, true });
        instance->Events = EventQueue::Create(arena, { &instance->Wake, Clock, WakeEvent });
        Windowing::Initialize(arena);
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
        ShutdownProcess();
        EventQueue::Destroy(instance->Events);
        SArena_Release(arena);
        return result;
    }

    int RunHeadless(const Config& config)
    {
        SArena* arena = SArena_Create({ .Name = "headless host" });
        HeadlessHost* host = SArena_Push<HeadlessHost>(arena);
        const SChar* appDataDirectory = ResolveConfiguredAppDataDirectory(config, host->AppDataDirectoryPath, FileSystem::MaxPathLength);
        SEvent* wake = &host->Wake;

        InitializeProcess({ config.AppName, config.LogName, appDataDirectory, false });
        EventQueue::Queue* events = EventQueue::Create(arena, { wake, Clock, WakeEvent });

        ContextDesc desc = {};
        desc.App = &config;
        desc.AppDataDirectory = appDataDirectory;
        desc.Events = events;
        desc.Headless = true;
        Context* context = CreateContext(desc);

        FrameOutput last = {};
        last.Reasons = UI::FrameReason::Window;
        u64 lastTimeUs = 0;
        bool hasFrame = false;
        for (;;)
        {
            const bool waited = WaitForFrame(wake, last);
            for (u64 sinceUs = NowUs() - lastTimeUs; hasFrame && sinceUs < c_minHeadlessFrameIntervalUs; sinceUs = NowUs() - lastTimeUs)
            {
                SEventWaitFor(wake, (u32)((c_minHeadlessFrameIntervalUs - sinceUs + 999) / 1000));
            }

            const u64 now = NowUs();
            FrameInput input = {};
            input.TimeUs = now;
            input.DeltaUs = hasFrame && !waited ? now - lastTimeUs : 0;
            last = RunFrame(context, input);
            lastTimeUs = now;
            hasFrame = true;
            if (last.ShutdownRequested) break;
        }

        BeginProcessShutdown();
        DestroyContext(context);
        ShutdownProcess();
        EventQueue::Destroy(events);
        SArena_Release(arena);
        return 0;
    }

    namespace Settings
    {
        namespace
        {
            constexpr u32 c_maxRegisteredSections = 16;
            constexpr u64 c_maxSettingsBytes = 16ull * 1024 * 1024;

            struct Snapshot
            {
                SArena* Storage = nullptr;
                const char* Data = nullptr;
                u32 Length = 0;
                bool Written = false;

                void Write(const SChar* path)
                {
                    Written = FileSystem::WriteEntireFileAtomic(path, Data, Length);
                    if (!Written) Log::Warn(S("Settings: failed to save '%s'"), path);
                }

                void Release()
                {
                    SArena_Release(Storage);
                    *this = {};
                }
            };
        }

        struct Internal::State
        {
            SChar Path[FileSystem::MaxPathLength] = {};
            Json::Value LoadedRoot = {};
            bool HasLoadedRoot = false;
            bool SaveAfterInitialization = false;
            bool ShuttingDown = false;
            Tasks::Handle Writer = Tasks::InvalidHandle;
            Snapshot Active;
            Snapshot Pending;
            u32 SaveSuppressionDepth = 0;
            Section Sections[c_maxRegisteredSections] = {};
            u32 SectionCount = 0;
        };

        namespace
        {
            Internal::State* g_settings = nullptr;

            bool SavesSuppressed() { return g_settings->SaveSuppressionDepth > 0; }

            void SuppressSaves(bool suppress)
            {
                if (suppress)
                {
                    g_settings->SaveSuppressionDepth++;
                }
                else if (g_settings->SaveSuppressionDepth > 0)
                {
                    g_settings->SaveSuppressionDepth--;
                }
            }

            bool ResolveSettingsPath(Internal::State* settings, const SChar* appDataDirectory)
            {
                if (!appDataDirectory || appDataDirectory[0] == u'\0') return false;
                return FileSystem::JoinPath(appDataDirectory, S("config.json"), settings->Path, FileSystem::MaxPathLength);
            }

            enum class FileState : u8
            {
                Missing,
                Loaded,
                Unreadable,
                Invalid
            };

            FileState ParseSettingsFile(SArena* arena, SArena* scratch, const SChar* path, Json::Value* out)
            {
                byte* rawBytes = nullptr;
                u64 byteCount = 0;
                if (!FileSystem::ReadEntireFile(path, scratch, &rawBytes, &byteCount, c_maxSettingsBytes))
                {
                    return FileSystem::GetSize(path) > c_maxSettingsBytes ? FileState::Invalid : FileState::Unreadable;
                }

                u32 utf8Length = (u32)byteCount;
                u32 wideLength = SStr_FromUtf8((const char*)rawBytes, utf8Length, nullptr, 0);
                if (wideLength == 0) return FileState::Missing;

                SChar* wideText = SArena_PushArrayRaw<SChar>(scratch, (size_t)wideLength + 1);
                SStr_FromUtf8((const char*)rawBytes, utf8Length, wideText, wideLength);
                wideText[wideLength] = u'\0';

                bool parseOk = false;
                Json::Value root = Json::Parse(arena, wideText, wideLength, &parseOk);
                if (!parseOk || !Json::IsObject(&root)) return FileState::Invalid;

                *out = root;
                return FileState::Loaded;
            }

            // The file and its UTF-16 copy are needed only while parsing, which copies what it keeps
            // into the arena.
            FileState ReadSettingsFile(SArena* arena, const SChar* path, Json::Value* out)
            {
                if (!FileSystem::Exists(path)) return FileState::Missing;
                const SArenaTemp scratch = SArena_BeginScratch(arena);
                const FileState state = ParseSettingsFile(arena, scratch.Arena, path, out);
                SArena_EndScratch(scratch);
                return state;
            }

            void WriteActive(void* user)
            {
                auto* settings = (Internal::State*)user;
                settings->Active.Write(settings->Path);
            }

            // Called on the frame thread, both to start the first write and on each completion.
            void AdvanceWriter(void* user)
            {
                auto* settings = (Internal::State*)user;
                settings->Writer = Tasks::InvalidHandle;
                settings->Active.Release();
                if (!settings->Pending.Storage) return;

                settings->Active = settings->Pending;
                settings->Pending = {};
                settings->Writer = Tasks::Submit(WriteActive, AdvanceWriter, settings);
                if (Tasks::IsValid(settings->Writer)) return;

                Log::Warn(S("Settings: could not schedule a write; saving '%s' synchronously"), settings->Path);
                WriteActive(settings);
                settings->Active.Release();
            }

            void StopWriter(bool flush)
            {
                if (!Tasks::IsValid(g_settings->Writer)) return;
                // Cancel joins a running write but can also prevent it from starting.
                Tasks::Cancel(g_settings->Writer);
                g_settings->Writer = Tasks::InvalidHandle;
                auto& latest = g_settings->Pending.Storage ? g_settings->Pending : g_settings->Active;
                if (flush && !latest.Written) latest.Write(g_settings->Path);
                g_settings->Active.Release();
                g_settings->Pending.Release();
            }

            bool WriteJsonFile(SArena* arena, const Json::Value& root, bool deferred)
            {
                const SChar* json = Json::Serialize(arena, root, true);
                if (!json) return false;

                const u32 jsonLength = SStr_Length(json);
                const u32 utf8Length = SStr_ToUtf8(json, jsonLength, nullptr, 0);
                if (utf8Length == 0) return false;

                // Section callbacks and JSON belong to the frame thread. Only the bytes cross threads.
                if (deferred) g_settings->Pending.Release();
                SArena* storage = deferred ? SArena_Create({ .Name = "settings write", .Reserve = utf8Length }) : arena;
                char* utf8 = SArena_PushArrayRaw<char>(storage, utf8Length);
                SStr_ToUtf8(json, jsonLength, utf8, utf8Length);
                if (!deferred)
                {
                    StopWriter(false);
                    return FileSystem::WriteEntireFileAtomic(g_settings->Path, utf8, utf8Length);
                }
                g_settings->Pending = { storage, utf8, utf8Length };
                if (!Tasks::IsValid(g_settings->Writer)) AdvanceWriter(g_settings);
                return true;
            }

            const Json::Value* GetLoadedSection(const SChar* name)
            {
                if (!g_settings->HasLoadedRoot || !name || !Json::IsObject(&g_settings->LoadedRoot)) return nullptr;
                return Json::Get(&g_settings->LoadedRoot, name);
            }

            bool IsRegistered(const SChar* name)
            {
                for (u32 i = 0; i < g_settings->SectionCount; i++)
                    if (SStr_Compare(g_settings->Sections[i].Name, name) == 0) return true;
                return false;
            }

            void LoadSection(const Section& section)
            {
                if (!section.Load) return;
                SuppressSaves(true);
                section.Load(GetLoadedSection(section.Name), section.UserData);
                SuppressSaves(false);
            }

            bool SetAside(const SChar* path, SChar* asidePath, u32 capacity)
            {
                SChar directory[FileSystem::MaxPathLength];
                SStr_Copy(directory, path);
                for (u32 i = SStr_Length(directory); i > 0; --i)
                {
                    if (directory[i - 1] != u'/' && directory[i - 1] != u'\\') continue;
                    directory[i - 1] = 0;
                    break;
                }
                for (u32 n = 1; n <= 99; n++)
                {
                    SChar name[40];
                    if (n == 1) SStr_Copy(name, S("config.unreadable.json"));
                    else SStr_Format(name, S("config.unreadable-%u.json"), n);
                    if (!FileSystem::JoinPath(directory, name, asidePath, capacity)) return false;
                    if (FileSystem::Exists(asidePath)) continue;
                    return FileSystem::RenameFile(path, asidePath);
                }
                return false;
            }
        }

        Internal::State* Internal::Create(SArena* permanentArena, const SChar* appDataDirectory)
        {
            State* settings = SArena_Push<State>(permanentArena);
            if (!ResolveSettingsPath(settings, appDataDirectory)) return settings;

            const FileState state = ReadSettingsFile(permanentArena, settings->Path, &settings->LoadedRoot);
            settings->HasLoadedRoot = state == FileState::Loaded;
            if (state == FileState::Unreadable)
            {
                Log::Error(S("Settings: '%s' could not be read; settings won't be saved, so it isn't overwritten"), settings->Path);
                settings->Path[0] = u'\0';
            }
            else if (state == FileState::Invalid)
            {
                SChar aside[FileSystem::MaxPathLength];
                if (SetAside(settings->Path, aside, FileSystem::MaxPathLength))
                {
                    Log::Warn(S("Settings: '%s' isn't valid settings; moved it to '%s' and started from defaults"), settings->Path, aside);
                }
                else
                {
                    Log::Error(
                        S("Settings: '%s' isn't valid settings and couldn't be moved aside; settings won't be saved, so it isn't overwritten"),
                        settings->Path);
                    settings->Path[0] = u'\0';
                }
            }
            return settings;
        }

        void Internal::Bind(State* settings) { g_settings = settings; }

        void Internal::CompleteInitialization()
        {
            if (!g_settings->SaveAfterInitialization) return;
            g_settings->SaveAfterInitialization = false;
            Save();
        }

        void RequestSaveAfterInitialization() { g_settings->SaveAfterInitialization = true; }

        void RegisterSection(const Section& section)
        {
            if (!section.Name || !section.Save)
            {
                Log::Info(S("Settings: registered sections require a name and save callback"));
                return;
            }

            if (IsRegistered(section.Name))
            {
                Log::Error(S("Settings: section '%s' is already registered; ignoring the second registration"), section.Name);
                return;
            }

            if (g_settings->SectionCount >= c_maxRegisteredSections)
            {
                Log::Error(S("Settings: cannot register section '%s'; %u sections are the most, so it won't be saved"), section.Name,
                    c_maxRegisteredSections);
                return;
            }

            g_settings->Sections[g_settings->SectionCount++] = section;
            LoadSection(section);
        }

        void Internal::SaveSections(bool deferred)
        {
            if (SavesSuppressed() || g_settings->Path[0] == u'\0') return;

            const SArenaTemp scratch = SArena_BeginScratch();
            Json::Value root = Json::MakeObject(scratch.Arena, g_settings->SectionCount);

            for (u32 i = 0; i < g_settings->SectionCount; i++)
            {
                Section& section = g_settings->Sections[i];
                if (!section.Name || !section.Save) continue;
                Json::ObjectSet(scratch.Arena, &root, section.Name, section.Save(scratch.Arena, section.UserData));
            }

            const Json::Value* loaded = g_settings->HasLoadedRoot ? &g_settings->LoadedRoot : nullptr;
            for (u32 i = 0; loaded && Json::IsObject(loaded) && i < loaded->ObjectValue.Count; i++)
            {
                const Json::Member& member = loaded->ObjectValue.Members[i];
                if (IsRegistered(member.Key)) continue;
                Json::ObjectSet(scratch.Arena, &root, member.Key, member.Value);
            }

            if (!WriteJsonFile(scratch.Arena, root, deferred && !g_settings->ShuttingDown))
            {
                Log::Warn(S("Settings: failed to save '%s'"), g_settings->Path);
            }
            SArena_EndScratch(scratch);
        }

        void Save() { Internal::SaveSections(false); }

        void Internal::Shutdown()
        {
            g_settings->ShuttingDown = true;
            StopWriter(true);
        }
    }
}
