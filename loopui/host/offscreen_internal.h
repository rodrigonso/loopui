#pragma once
#include "loopui/core/time.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/host/context_internal.h"

namespace Host::Offscreen
{
    struct Instance;

    struct Desc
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
    };

    Instance* Create(const Desc& desc);
    void Destroy(Instance* instance);

    void DestroyApp(Instance* instance, const void* unloadingModuleBase = nullptr, u64 unloadingModuleSize = 0);
    void CreateApp(Instance* instance, const Config* app, const SChar* appDataDirectory);

    EventQueue::Queue* GetEvents(Instance* instance);
    Context* GetContext(Instance* instance);

    const FrameOutput& Step(Instance* instance, u64 deltaUs);
    const FrameOutput& GetLastOutput(Instance* instance);

    void Resize(Instance* instance, Size32 size, f32 scale);
    Size32 GetSize(Instance* instance);
    f32 GetScale(Instance* instance);

    // The OS settings the app sees from the next frame, as when a person changes them.
    void SetSystemDark(Instance* instance, bool dark);
    void SetReducedMotion(Instance* instance, bool reduced);
    const UI::Environment& GetEnvironment(Instance* instance);

    // The app's local time: Time::GetLocalDateTime. Setting it moves it there; it keeps moving with frame time.
    void SetClock(Instance* instance, const Time::DateTime& time);
    Time::DateTime GetClock(Instance* instance);

    Renderer::FramePixels ReadFrame(Instance* instance, Rect32 region, SArena* arena);
}
