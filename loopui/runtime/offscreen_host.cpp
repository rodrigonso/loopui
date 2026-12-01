#include "loopui/pch.h"
#include "loopui/runtime/offscreen_host.h"

namespace Runtime::Offscreen
{
    namespace
    {
        constexpr u64 c_startTimeUs = 1000000;
    }

    struct Host
    {
        SArena* Arena = nullptr;
        SArena* ClipboardArena = nullptr;
        SChar* ClipboardText = nullptr;
        u32 ClipboardLength = 0;
        EventQueue::Queue* Events = nullptr;
        Renderer::Target* Target = nullptr;
        Context* Context = nullptr;
        Environment Environment = {};
        Size32 Size = {};
        u64 TimeUs = c_startTimeUs;
        // The local time, in Time::Internal::ToLocalMs's milliseconds, when TimeUs was c_startTimeUs.
        i64 ClockBaseMs = 0;
        FrameOutput Last = {};
    };

    namespace
    {
        i64 LocalMs(const Host* host) { return host->ClockBaseMs + (i64)((host->TimeUs - c_startTimeUs) / 1000); }

        void PublishClock(const Host* host) { Time::Internal::SetLocalClock(LocalMs(host)); }
    }

    namespace
    {
        u64 Clock(void* user) { return ((Host*)user)->TimeUs; }

        void Wake(void*) {}

        bool SetClipboardText(void* user, const SChar* text, u32 length)
        {
            Host* host = (Host*)user;
            SArena_Reset(host->ClipboardArena);
            host->ClipboardText = SArena_PushArrayNoZero<SChar>(host->ClipboardArena, (size_t)length + 1);
            memcpy(host->ClipboardText, text, (size_t)length * sizeof(SChar));
            host->ClipboardText[length] = 0;
            host->ClipboardLength = length;
            return true;
        }

        SChar* GetClipboardText(void* user, SArena* arena, u32* outLength)
        {
            const Host* host = (const Host*)user;
            *outLength = host->ClipboardLength;
            if (!host->ClipboardText) return nullptr;
            auto* text = (SChar*)SArena_Alloc(arena, ((size_t)host->ClipboardLength + 1) * sizeof(SChar), alignof(SChar));
            memcpy(text, host->ClipboardText, ((size_t)host->ClipboardLength + 1) * sizeof(SChar));
            return text;
        }

        void RunWindowCommand(void* user, WindowCommand command)
        {
            Host* host = (Host*)user;
            if (command == WindowCommand::Close) RequestShutdown();
            else if (command == WindowCommand::ToggleMaximize) host->Environment.Maximized = !host->Environment.Maximized;
        }

        Size32 Physical(Size32 size, f32 scale) { return { (u32)(size.Width * scale + 0.5f), (u32)(size.Height * scale + 0.5f) }; }
    }

    Host* Create(const HostDesc& desc)
    {
        S_FAIL_IF(desc.Size.Width == 0 || desc.Size.Height == 0 || !(desc.Scale > 0), S("An offscreen host needs a size and scale"));
        SArena* arena = SArena_Create({ .Name = "offscreen host" });
        Host* host = SArena_Push<Host>(arena);
        *host = {};
        host->Arena = arena;
        host->ClipboardArena = SArena_Create({ .Name = "clipboard", .Trim = SArenaTrim::Decommit });
        host->Events = EventQueue::Create(arena, { .User = host, .Clock = Clock, .Wake = Wake, .VirtualTime = true });
        host->Target = Renderer::CreateTextureTarget();
        host->Size = desc.Size;
        host->Environment.Viewport = Physical(desc.Size, desc.Scale);
        host->Environment.Scale = desc.Scale;
        host->Environment.SystemDark = desc.SystemDark;
        host->Environment.ReducedMotion = desc.ReducedMotion;
        host->Environment.Automated = true;
        host->ClockBaseMs = Time::Internal::ToLocalMs(desc.Clock.Year ? desc.Clock : Time::Internal::GetSystemLocalDateTime());
        PublishClock(host);

        ContextDesc context = {};
        context.App = desc.App;
        context.AppDataDirectory = desc.AppDataDirectory;
        context.Events = host->Events;
        context.Services = { host, SetClipboardText, GetClipboardText, RunWindowCommand };
        context.Environment = host->Environment;
        host->Context = CreateContext(context);
        Log::Internal::FlushDeferred();
        return host;
    }

    void DestroyApp(Host* host, const void* unloadingModuleBase, u64 unloadingModuleSize)
    {
        if (!host) return;
        if (host->Context)
        {
            DestroyContext(host->Context);
            host->Context = nullptr;
        }
        if (host->Events)
        {
            if (unloadingModuleBase && unloadingModuleSize)
            {
                S_FAIL_IF(EventQueue::FindCallInRange(host->Events, unloadingModuleBase, unloadingModuleSize) != nullptr,
                    S("A queued Runtime::EventQueue::Call points into the unloading hot-reload module. Stop and join background "
                      "threads in App::Shutdown() before returning."));
            }
            EventQueue::Clear(host->Events);
        }
        host->Last = {};
        host->ClipboardText = nullptr;
        host->ClipboardLength = 0;
        if (host->ClipboardArena) SArena_Reset(host->ClipboardArena);
    }

    void CreateApp(Host* host, const Config* app, const SChar* appDataDirectory)
    {
        S_FAIL_IF(!host || !app, S("Offscreen::CreateApp needs a host and app config"));
        S_FAIL_IF(host->Context != nullptr, S("DestroyApp must be called before CreateApp"));
        host->TimeUs = c_startTimeUs;
        host->Last = {};
        PublishClock(host);

        ContextDesc context = {};
        context.App = app;
        context.AppDataDirectory = appDataDirectory;
        context.Events = host->Events;
        context.Services = { host, SetClipboardText, GetClipboardText, RunWindowCommand };
        context.Environment = host->Environment;
        host->Context = CreateContext(context);
    }

    void Destroy(Host* host)
    {
        DestroyApp(host);
        EventQueue::Destroy(host->Events);
        Renderer::DestroyTarget(host->Target);
        SArena_Release(host->ClipboardArena);
        SArena_Release(host->Arena);
        Time::Internal::ClearLocalClock();
    }

    EventQueue::Queue* GetEvents(Host* host) { return host->Events; }

    Context* GetContext(Host* host) { return host->Context; }

    const FrameOutput& Step(Host* host, u64 deltaUs)
    {
        if (host->Last.ShutdownRequested) return host->Last;
        host->TimeUs += deltaUs;
        PublishClock(host);
        FrameInput input = {};
        input.TimeUs = host->TimeUs;
        input.DeltaUs = deltaUs;
        input.Environment = host->Environment;
        input.Target = host->Target;
        host->Last = Frame(host->Context, input);
        return host->Last;
    }

    const FrameOutput& GetLastOutput(Host* host) { return host->Last; }

    void Resize(Host* host, Size32 size, f32 scale)
    {
        S_FAIL_IF(size.Width == 0 || size.Height == 0 || !(scale > 0), S("An offscreen host needs a size and scale"));
        host->Size = size;
        host->Environment.Viewport = Physical(size, scale);
        host->Environment.Scale = scale;
    }

    Size32 GetSize(Host* host) { return host->Size; }

    f32 GetScale(Host* host) { return host->Environment.Scale; }

    void SetSystemDark(Host* host, bool dark) { host->Environment.SystemDark = dark; }

    void SetReducedMotion(Host* host, bool reduced) { host->Environment.ReducedMotion = reduced; }

    const Environment& GetEnvironment(Host* host) { return host->Environment; }

    void SetClock(Host* host, const Time::DateTime& time)
    {
        host->ClockBaseMs = Time::Internal::ToLocalMs(time) - (i64)((host->TimeUs - c_startTimeUs) / 1000);
        PublishClock(host);
    }

    Time::DateTime GetClock(Host* host) { return Time::Internal::FromLocalMs(LocalMs(host)); }

    Renderer::FramePixels ReadFrame(Host* host, Rect32 region, SArena* arena) { return Renderer::ReadTarget(host->Target, region, arena); }
}
