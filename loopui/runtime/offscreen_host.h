#pragma once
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
    };

    Host* Create(const HostDesc& desc);
    void Destroy(Host* host);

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

    Renderer::FramePixels ReadFrame(Host* host, Rect32 region, SArena* arena);
}
