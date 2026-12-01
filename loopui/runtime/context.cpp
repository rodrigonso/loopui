#include "loopui/pch.h"
#include "loopui/runtime/context.h"
#include "loopui/runtime/settings.h"
#include "loopui/core/perf.h"
#include "loopui/core/time.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/http/http.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/shader_internal.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/ui/debug_overlay.h"
#include "loopui/ui/settings.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/ui.h"

namespace Runtime
{
    namespace
    {
        constexpr u64 c_maxFrameDeltaUs = 100000;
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

        Environment Env = {};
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
            UI::EndFrameData();
            ResetFrameArena(context);
            context->FrameOpen = false;
        }

        void Dispatch(Context* context)
        {
            EventQueue::Event evt;
            while (EventQueue::Pop(context->Events, &evt))
            {
                if (context->Headless)
                {
                    if (evt.Kind == EventQueue::EventKind::Call) evt.Fn(evt.Data);
                    Input::Internal::Drop::Release(evt.DropPayload);
                    continue;
                }

                switch (evt.Kind)
                {
                case EventQueue::EventKind::PointerMove:
                {
                    UI::PushEvent({
                        .Kind = UI::EventKind::MouseMove,
                        .Position = evt.PointerPosition,
                        .TimestampUs = evt.TimestampUs,
                    });
                    break;
                }
                case EventQueue::EventKind::PointerButton:
                {
                    UI::PushEvent({
                        .Kind = evt.PointerDown ? UI::EventKind::PointerDown : UI::EventKind::PointerUp,
                        .Modifiers = evt.Modifiers,
                        .PointerButton = evt.PointerButton,
                        .TimestampUs = evt.TimestampUs,
                    });
                    break;
                }
                case EventQueue::EventKind::Scroll:
                {
                    UI::PushEvent({
                        .Kind = UI::EventKind::Scroll,
                        .Modifiers = evt.Modifiers,
                        .ScrollDeltaX = evt.Scroll.X,
                        .ScrollDeltaY = evt.Scroll.Y,
                        .ScrollUnit = evt.Scroll.Unit,
                        .TimestampUs = evt.TimestampUs,
                    });
                    break;
                }
                case EventQueue::EventKind::Key:
                {
                    UI::PushEvent({
                        .Kind = UI::EventKind::Key,
                        .Modifiers = evt.Modifiers,
                        .ConsumedModifiers = evt.ConsumedModifiers,
                        .Key = evt.Key,
                        .IsText = evt.IsText,
                        .KeyPhase = evt.KeyPhase,
                        .TimestampUs = evt.TimestampUs,
                    });
                    break;
                }
                case EventQueue::EventKind::Text:
                {
                    if (evt.CodePoint >= 32 && evt.CodePoint != 0x7F)
                    {
                        UI::Event textEvent = {};
                        textEvent.Kind = UI::EventKind::Text;
                        textEvent.CodePoint = evt.CodePoint;
                        textEvent.TimestampUs = evt.TimestampUs;
                        UI::PushEvent(textEvent);
                    }
                    break;
                }
                case EventQueue::EventKind::InputReset:
                {
                    UI::PushEvent({
                        .Kind = UI::EventKind::InputReset,
                        .TimestampUs = evt.TimestampUs,
                    });
                    break;
                }
                case EventQueue::EventKind::Call:
                {
                    evt.Fn(evt.Data);
                    break;
                }
                case EventQueue::EventKind::DropEnter:
                case EventQueue::EventKind::DropMove:
                case EventQueue::EventKind::DropLeave:
                case EventQueue::EventKind::Drop:
                {
                    UI::Event dropEvent = {};
                    dropEvent.Kind = evt.Kind == EventQueue::EventKind::DropEnter  ? UI::EventKind::DropEnter
                                   : evt.Kind == EventQueue::EventKind::DropMove   ? UI::EventKind::DropMove
                                   : evt.Kind == EventQueue::EventKind::DropLeave  ? UI::EventKind::DropLeave
                                                                                   : UI::EventKind::Drop;
                    dropEvent.Position = evt.PointerPosition;
                    dropEvent.TimestampUs = evt.TimestampUs;
                    dropEvent.DropSummary = evt.DropSummary;
                    dropEvent.DropPayload = evt.DropPayload;
                    UI::PushEvent(dropEvent);
                    break;
                }
                }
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
            Perf::Count(Perf::Counter::RequestedInput, (reasons & FrameReason::Input) != 0);
            Perf::Count(Perf::Counter::RequestedAnimation, (reasons & FrameReason::Animation) != 0);
            Perf::Count(Perf::Counter::RequestedLayout, (reasons & FrameReason::Layout) != 0);
            Perf::Count(Perf::Counter::RequestedWindow, (reasons & FrameReason::Window) != 0);

            const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
            const Renderer::FrameTimings timings = Renderer::GetFrameTimings();
            const f32 cpuMs = (f32)((f64)(Time::GetHighResTicks() - frameStartTick) * ticksToMs) - timings.WaitMs;
            Perf::EndFrame(cpuMs > 0.0f ? cpuMs : 0.0f, (f32)((f64)buildTicks * ticksToMs), timings.GpuMs, (u64)SArena_Peak(context->FrameArena));
        }
    }

    void MakeCurrent(Context* context)
    {
        g_current = context;
        Settings::Internal::Bind(context ? context->Settings : nullptr);
        Icons::Internal::Bind(context ? context->Icons : nullptr);
        Image::Internal::BindContext(context);
        Renderer::Internal::BindShaderContext(context);
        UI::Internal::Bind(context ? context->Ui : nullptr);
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
            .TrimMinimum = 1024 * 1024, .GuardResets = Runtime::c_frameMemory });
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

        MakeCurrent(context);
        context->Settings = Settings::Internal::Create(arena, appDataDirectory);
        Settings::Internal::Bind(context->Settings);
        context->Icons = Icons::Internal::Create(arena);
        Icons::Internal::Bind(context->Icons);
        if (!context->Headless) context->Ui = UI::Internal::Create(arena, context->FrameArena, context->App.Themes);

        Crash::NoteFrame(SCurrentThreadId(), 0);
        Crash::NotePhase(Crash::Phase::Initialize);
        if (context->App.Initialize) context->App.Initialize(arena, context->FrameArena, appDataDirectory);
        Crash::NotePhase(Crash::Phase::None);
        if (context->Ui) UI::Internal::CompleteRegistration();
        Settings::Internal::CompleteInitialization();
        return context;
    }

    void DestroyContext(Context* context)
    {
        MakeCurrent(context);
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
        Renderer::Internal::ReleaseShadersOwnedBy(context);
        MakeCurrent(nullptr);

        SArena_Release(context->FrameArena);
        SArena_Release(context->PermanentArena);
    }

    FrameOutput Frame(Context* context, const FrameInput& input)
    {
        const u64 frameStartTick = Time::GetHighResTicks();
        MakeCurrent(context);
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
        if (systemAppearanceChanged && UI::Settings::IsFollowingSystemTheme()) UI::Settings::Internal::RefreshTheme();
        UI::Theme::Internal::UpdateTransitions();
        Renderer::SetDefaultFont(UI::Theme::FontFamily(), (u16)UI::Theme::FontSize());

        const Color clearColor = UI::Theme::GetColor(UI::Theme::ColorToken::Background);
        Renderer::BeginFrame(input.Target, context->Env.Viewport, context->Env.Scale, clearColor);
        UI::BeginFrame(context->Env.Viewport, context->Env.Scale, context->Env.DoubleClickTimeMs);

        Crash::NoteFrame(SCurrentThreadId(), UI::GetCurrentFrame());
        Crash::NotePhase(Crash::Phase::Dispatch);
        Dispatch(context);
        if (context->ShutdownRequested)
        {
            Crash::NotePhase(Crash::Phase::None);
            Renderer::CancelFrame();
            UI::EndFrameData();
            ResetFrameArena(context);
            return FinishOutput(context, output);
        }

        Crash::NotePhase(Crash::Phase::Begin);
        if (context->App.Begin) context->App.Begin();
        const u64 buildStartTick = Time::GetHighResTicks();
        Crash::NotePhase(Crash::Phase::Build);
        UI::Build();
        context->App.Build();
        UI::Internal::CheckBalanced(S("App::Build"));
        UI::Internal::DebugOverlay::Build();
        const u64 buildEndTick = Time::GetHighResTicks();
        UI::EndFrame();
        Renderer::EndFrame();

        Crash::NotePhase(Crash::Phase::End);
        if (context->App.End) context->App.End();
        Crash::NotePhase(Crash::Phase::None);
        UI::Internal::DebugOverlay::RecordFrame(frameStartTick);
        context->FrameOpen = true;
        if (Perf::IsEnabled()) RecordPerf(context, frameStartTick, buildEndTick - buildStartTick);

        output.Frame = UI::GetCurrentFrame();
        output.Cursor = UI::GetFrameCursor();
        output.Dark = UI::Settings::IsEffectiveThemeDark();
        output.DragAreas = UI::Internal::GetDragAreas(&output.DragAreaCount);
        const UI::Internal::DropAnswer drop = UI::Internal::GetDropAnswer();
        output.DropAcceptedKinds = drop.AcceptedKinds;
        output.DropEventsRead = drop.EventsRead;
        return FinishOutput(context, output);
    }

    void RequestNextFrame(u32 reason) { Current()->FrameReasons |= reason; }

    void RequestFrameAfter(u64 delayUs)
    {
        Context* context = Current();
        const u64 deadlineUs = delayUs > UINT64_MAX - context->FrameTimeUs ? UINT64_MAX : context->FrameTimeUs + delayUs;
        if (!context->HasDeadline || deadlineUs < context->DeadlineUs)
        {
            context->DeadlineUs = deadlineUs;
            context->HasDeadline = true;
        }
    }

    u64 GetFrameTimeUs() { return Current()->FrameTimeUs; }

    f32 GetFrameDeltaMs() { return (f32)Current()->FrameDeltaUs / 1000.0f; }

    void RequestShutdown() { Current()->ShutdownRequested = true; }

    const Environment& GetEnvironment() { return Current()->Env; }

    void RequestWindowCommand(WindowCommand command)
    {
        const Services& services = Current()->HostServices;
        if (services.WindowCommand) services.WindowCommand(services.User, command);
    }

    bool Clipboard::SetText(const SChar* text, u32 length)
    {
        const Services& services = Current()->HostServices;
        return services.SetClipboardText && services.SetClipboardText(services.User, text, length);
    }

    SChar* Clipboard::GetText(SArena* arena, u32* outLength)
    {
        const Services& services = Current()->HostServices;
        if (!services.GetClipboardText)
        {
            *outLength = 0;
            return nullptr;
        }
        return services.GetClipboardText(services.User, arena, outLength);
    }

    EventQueue::Queue* EventQueue::Current() { return g_current ? g_current->Events : nullptr; }
}
