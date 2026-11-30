#pragma once
#include "loopui/core/time.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/context.h"

namespace Runtime::Offscreen
{
    struct Host;

    struct HostDesc
    {
        const Config* App = nullptr;
        const SChar* AppDataDirectory = nullptr;
        Size32 Size = { 1280, 800 };
        f32 Scale = 1.0f;
        bool SystemDark = true;
        bool ReducedMotion = false;
        // The local time the app sees at its first frame, which then moves with frame time. Year 0
        // takes the system's time. The clock is the process's: one host at a time sets it.
        Time::DateTime Clock = {};
    };

    Host* Create(const HostDesc& desc);
    void Destroy(Host* host);

    void DestroyApp(Host* host, const void* unloadingModuleBase = nullptr, u64 unloadingModuleSize = 0);
    void CreateApp(Host* host, const Config* app, const SChar* appDataDirectory);

    EventQueue::Queue* GetEvents(Host* host);
    Context* GetContext(Host* host);

    const FrameOutput& Step(Host* host, u64 deltaUs);
    const FrameOutput& GetLastOutput(Host* host);

    void Resize(Host* host, Size32 size, f32 scale);
    Size32 GetSize(Host* host);
    f32 GetScale(Host* host);

    // The OS settings the app sees from the next frame, as when a person changes them.
    void SetSystemDark(Host* host, bool dark);
    void SetReducedMotion(Host* host, bool reduced);
    const Environment& GetEnvironment(Host* host);

    // The app's local time: Time::GetLocalDateTime. Setting it moves it there; it keeps moving with frame time.
    void SetClock(Host* host, const Time::DateTime& time);
    Time::DateTime GetClock(Host* host);

    Renderer::FramePixels ReadFrame(Host* host, Rect32 region, SArena* arena);
}
