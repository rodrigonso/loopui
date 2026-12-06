#include "loopui/pch.h"
#include "loopui/core/time_internal.h"
#include "loopui/host/offscreen_internal.h"
#include "loopui/platform/logging/logger_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"

namespace Host::Offscreen
{
    namespace
    {
        constexpr u64 c_startTimeUs = 1000000;
    }

    struct Instance
    {
        SArena* Arena = nullptr;
        SArena* ClipboardArena = nullptr;
        SChar* ClipboardText = nullptr;
        u32 ClipboardLength = 0;
        EventQueue::Queue* Events = nullptr;
        Renderer::Target* Target = nullptr;
        Context* Context = nullptr;
        UI::Environment Environment = {};
        Size32 Size = {};
        u64 TimeUs = c_startTimeUs;
        // The local time, in Time::Internal::ToLocalMs's milliseconds, when TimeUs was c_startTimeUs.
        i64 ClockBaseMs = 0;
        FrameOutput Last = {};
    };

    namespace
    {
        i64 LocalMs(const Instance* instance) { return instance->ClockBaseMs + (i64)((instance->TimeUs - c_startTimeUs) / 1000); }

        void PublishClock(const Instance* instance) { Time::Internal::SetLocalClock(LocalMs(instance)); }

        u64 Clock(void* userData) { return ((Instance*)userData)->TimeUs; }

        void Wake(void*) {}

        bool SetClipboardText(void* userData, const SChar* text, u32 length)
        {
            Instance* instance = (Instance*)userData;
            SArena_Reset(instance->ClipboardArena);
            instance->ClipboardText = SArena_PushArrayNoZero<SChar>(instance->ClipboardArena, (size_t)length + 1);
            memcpy(instance->ClipboardText, text, (size_t)length * sizeof(SChar));
            instance->ClipboardText[length] = 0;
            instance->ClipboardLength = length;
            return true;
        }

        SChar* GetClipboardText(void* userData, SArena* arena, u32* outLength)
        {
            const Instance* instance = (const Instance*)userData;
            *outLength = instance->ClipboardLength;
            if (!instance->ClipboardText) return nullptr;
            auto* text = (SChar*)SArena_Alloc(arena, ((size_t)instance->ClipboardLength + 1) * sizeof(SChar), alignof(SChar));
            memcpy(text, instance->ClipboardText, ((size_t)instance->ClipboardLength + 1) * sizeof(SChar));
            return text;
        }

        void RunWindowCommand(void* userData, UI::WindowCommand command)
        {
            Instance* instance = (Instance*)userData;
            if (command == UI::WindowCommand::Close) RequestShutdown();
            else if (command == UI::WindowCommand::ToggleMaximize) instance->Environment.Maximized = !instance->Environment.Maximized;
        }

        Size32 Physical(Size32 size, f32 scale) { return { (u32)(size.Width * scale + 0.5f), (u32)(size.Height * scale + 0.5f) }; }

        Context* CreateOffscreenContext(Instance* instance, const Config* app, const SChar* appDataDirectory)
        {
            ContextDesc context = {};
            context.App = app;
            context.AppDataDirectory = appDataDirectory;
            context.Events = instance->Events;
            context.Services = { instance, SetClipboardText, GetClipboardText, RunWindowCommand };
            context.Environment = instance->Environment;
            return CreateContext(context);
        }
    }

    Instance* Create(const Desc& desc)
    {
        S_FAIL_IF(desc.Size.Width == 0 || desc.Size.Height == 0 || !(desc.Scale > 0), S("An offscreen host needs a size and scale"));
        SArena* arena = SArena_Create({ .Name = "offscreen host" });
        Instance* instance = SArena_Push<Instance>(arena);
        *instance = {};
        instance->Arena = arena;
        instance->ClipboardArena = SArena_Create({ .Name = "clipboard", .Trim = SArenaTrim::Decommit });
        instance->Events = EventQueue::Create(arena, { .User = instance, .Clock = Clock, .Wake = Wake, .VirtualTime = true });
        instance->Target = Renderer::CreateTextureTarget();
        instance->Size = desc.Size;
        instance->Environment.Viewport = Physical(desc.Size, desc.Scale);
        instance->Environment.Scale = desc.Scale;
        instance->Environment.SystemDark = desc.SystemDark;
        instance->Environment.ReducedMotion = desc.ReducedMotion;
        instance->Environment.Automated = true;
        instance->ClockBaseMs = Time::Internal::ToLocalMs(desc.Clock.Year ? desc.Clock : Time::Internal::GetSystemLocalDateTime());
        PublishClock(instance);

        instance->Context = CreateOffscreenContext(instance, desc.App, desc.AppDataDirectory);
        Log::Internal::FlushDeferred();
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
            if (unloadingModuleBase && unloadingModuleSize)
            {
                S_FAIL_IF(EventQueue::FindCallInRange(instance->Events, unloadingModuleBase, unloadingModuleSize) != nullptr,
                    S("A queued EventQueue::Call points into the unloading hot-reload module. Stop and join background "
                      "threads in App::Shutdown() before returning."));
            }
            EventQueue::Clear(instance->Events);
        }
        instance->Last = {};
        instance->ClipboardText = nullptr;
        instance->ClipboardLength = 0;
        if (instance->ClipboardArena) SArena_Reset(instance->ClipboardArena);
    }

    void CreateApp(Instance* instance, const Config* app, const SChar* appDataDirectory)
    {
        S_FAIL_IF(!instance || !app, S("Offscreen::CreateApp needs a host and app config"));
        S_FAIL_IF(instance->Context != nullptr, S("DestroyApp must be called before CreateApp"));
        instance->TimeUs = c_startTimeUs;
        instance->Last = {};
        PublishClock(instance);

        instance->Context = CreateOffscreenContext(instance, app, appDataDirectory);
    }

    void Destroy(Instance* instance)
    {
        DestroyApp(instance);
        EventQueue::Destroy(instance->Events);
        Renderer::DestroyTarget(instance->Target);
        SArena_Release(instance->ClipboardArena);
        SArena_Release(instance->Arena);
        Time::Internal::ClearLocalClock();
    }

    EventQueue::Queue* GetEvents(Instance* instance) { return instance->Events; }

    Context* GetContext(Instance* instance) { return instance->Context; }

    const FrameOutput& Step(Instance* instance, u64 deltaUs)
    {
        if (instance->Last.ShutdownRequested) return instance->Last;
        instance->TimeUs += deltaUs;
        PublishClock(instance);
        FrameInput input = {};
        input.TimeUs = instance->TimeUs;
        input.DeltaUs = deltaUs;
        input.Environment = instance->Environment;
        input.Target = instance->Target;
        instance->Last = RunFrame(instance->Context, input);
        return instance->Last;
    }

    const FrameOutput& GetLastOutput(Instance* instance) { return instance->Last; }

    void Resize(Instance* instance, Size32 size, f32 scale)
    {
        S_FAIL_IF(size.Width == 0 || size.Height == 0 || !(scale > 0), S("An offscreen host needs a size and scale"));
        instance->Size = size;
        instance->Environment.Viewport = Physical(size, scale);
        instance->Environment.Scale = scale;
    }

    Size32 GetSize(Instance* instance) { return instance->Size; }

    f32 GetScale(Instance* instance) { return instance->Environment.Scale; }

    void SetSystemDark(Instance* instance, bool dark) { instance->Environment.SystemDark = dark; }

    void SetReducedMotion(Instance* instance, bool reduced) { instance->Environment.ReducedMotion = reduced; }

    const UI::Environment& GetEnvironment(Instance* instance) { return instance->Environment; }

    void SetClock(Instance* instance, const Time::DateTime& time)
    {
        instance->ClockBaseMs = Time::Internal::ToLocalMs(time) - (i64)((instance->TimeUs - c_startTimeUs) / 1000);
        PublishClock(instance);
    }

    Time::DateTime GetClock(Instance* instance) { return Time::Internal::FromLocalMs(LocalMs(instance)); }

    Renderer::FramePixels ReadFrame(Instance* instance, Rect32 region, SArena* arena)
    {
        return Renderer::ReadTarget(instance->Target, region, arena);
    }
}
