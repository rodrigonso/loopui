#pragma once
#include "loopui/ui/frame.h"

namespace UI::Internal
{
    struct HostCallbacks
    {
        void* User = nullptr;
        void (*RequestNextFrame)(void* user, u32 reason) = nullptr;
        void (*RequestFrameAfter)(void* user, u64 delayUs) = nullptr;
        void (*RequestWindowCommand)(void* user, WindowCommand command) = nullptr;
        void (*SaveSettings)(bool deferred) = nullptr;
        void (*RequestSaveSettings)() = nullptr;
    };

    struct FrameState;
    FrameState* CreateFrameState(SArena* permanentArena, const Environment& initialEnv, const HostCallbacks& host);
    void BindFrameState(FrameState* state);
    void SetFrameState(const Environment& env, u64 frameTimeUs, f32 frameDeltaMs);
    void SetMotionReduced(bool reduced);
    bool IsMotionReduced();
    bool IsFrameRequested();
    void SaveSettings();
    void SaveSettingsDeferred();
    void RequestSaveSettings();
}
