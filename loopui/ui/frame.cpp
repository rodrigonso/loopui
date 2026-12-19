#include "loopui/pch.h"
#include "loopui/ui/frame_internal.h"
#include "loopui/core/types/arena.h"

namespace UI
{
    struct Internal::FrameState
    {
        HostCallbacks Host = {};
        Environment Env = {};
        u64 FrameTimeUs = 0;
        f32 FrameDeltaMs = 0.0f;
        bool MotionReduced = false;
        bool FrameRequested = false;
    };

    namespace
    {
        Internal::FrameState* g_frame = nullptr;
    }

    Internal::FrameState* Internal::CreateFrameState(SArena* permanentArena, const Environment& initialEnv, const HostCallbacks& host)
    {
        FrameState* state = SArena_Push<FrameState>(permanentArena);
        state->Host = host;
        state->Env = initialEnv;
        state->MotionReduced = initialEnv.ReducedMotion;
        return state;
    }

    void Internal::BindFrameState(FrameState* state) { g_frame = state; }

    void Internal::SetFrameState(const Environment& env, u64 frameTimeUs, f32 frameDeltaMs)
    {
        if (!g_frame) return;
        g_frame->Env = env;
        g_frame->FrameTimeUs = frameTimeUs;
        g_frame->FrameDeltaMs = frameDeltaMs;
        g_frame->FrameRequested = false;
    }

    void Internal::SetMotionReduced(bool reduced)
    {
        if (g_frame) g_frame->MotionReduced = reduced;
    }

    bool Internal::IsMotionReduced() { return g_frame && g_frame->MotionReduced; }
    bool Internal::IsFrameRequested() { return g_frame && g_frame->FrameRequested; }

    void RequestNextFrame(u32 reason)
    {
        if (!g_frame || !g_frame->Host.RequestNextFrame) return;
        g_frame->FrameRequested = true;
        g_frame->Host.RequestNextFrame(g_frame->Host.User, reason);
    }

    void RequestFrameAfter(u64 delayUs)
    {
        if (g_frame && g_frame->Host.RequestFrameAfter) g_frame->Host.RequestFrameAfter(g_frame->Host.User, delayUs);
    }

    u64 GetFrameTimeUs() { return g_frame ? g_frame->FrameTimeUs : 0; }

    f32 GetFrameDeltaMs() { return g_frame ? g_frame->FrameDeltaMs : 0.0f; }

    const Environment& GetEnvironment()
    {
        static constexpr Environment c_default = {};
        return g_frame ? g_frame->Env : c_default;
    }

    void RequestWindowCommand(WindowCommand command)
    {
        if (g_frame && g_frame->Host.RequestWindowCommand) g_frame->Host.RequestWindowCommand(g_frame->Host.User, command);
    }

    void Internal::SaveSettings()
    {
        if (g_frame && g_frame->Host.SaveSettings) g_frame->Host.SaveSettings(false);
    }

    void Internal::SaveSettingsDeferred()
    {
        if (g_frame && g_frame->Host.SaveSettings) g_frame->Host.SaveSettings(true);
    }

    void Internal::RequestSaveSettings()
    {
        if (g_frame && g_frame->Host.RequestSaveSettings) g_frame->Host.RequestSaveSettings();
    }
}
