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
        bool (*SetClipboardText)(void* user, const SChar* text, u32 length) = nullptr;
        SChar* (*GetClipboardText)(void* user, SArena* arena, u32* outLength) = nullptr;
        void (*SaveSettings)(void* user) = nullptr;
        void (*RequestSaveSettings)(void* user) = nullptr;
    };

    struct FrameState;
    FrameState* CreateFrameState(SArena* permanentArena, const Environment& initialEnv, const HostCallbacks& host);
    void BindFrameState(FrameState* state);
    void SetFrameState(const Environment& env, u64 frameTimeUs, f32 frameDeltaMs);
    void SetMotionReduced(bool reduced);
    bool IsMotionReduced();
    void SaveSettings();
    void RequestSaveSettings();
}
