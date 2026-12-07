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
    };

    namespace
    {
        Internal::FrameState* g_frame = nullptr;
    }

    Internal::FrameState* Internal::CreateFrameState(SArena* permanentArena, const Environment& initialEnv, const HostCallbacks& host)
    {
        FrameState* state = SArena_PushAndZeroStruct(permanentArena, FrameState);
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
    }

    void Internal::SetMotionReduced(bool reduced)
    {
        if (g_frame) g_frame->MotionReduced = reduced;
    }

    bool Internal::IsMotionReduced() { return g_frame && g_frame->MotionReduced; }

    void RequestNextFrame(u32 reason)
    {
        if (g_frame && g_frame->Host.RequestNextFrame) g_frame->Host.RequestNextFrame(g_frame->Host.User, reason);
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

    bool Clipboard::SetText(const SChar* text, u32 length)
    {
        return g_frame && g_frame->Host.SetClipboardText && g_frame->Host.SetClipboardText(g_frame->Host.User, text, length);
    }

    SChar* Clipboard::GetText(SArena* arena, u32* outLength)
    {
        if (!g_frame || !g_frame->Host.GetClipboardText)
        {
            if (outLength) *outLength = 0;
            return nullptr;
        }
        return g_frame->Host.GetClipboardText(g_frame->Host.User, arena, outLength);
    }

    void Internal::SaveSettings()
    {
        if (g_frame && g_frame->Host.SaveSettings) g_frame->Host.SaveSettings(g_frame->Host.User);
    }

    void Internal::RequestSaveSettings()
    {
        if (g_frame && g_frame->Host.RequestSaveSettings) g_frame->Host.RequestSaveSettings(g_frame->Host.User);
    }
}
