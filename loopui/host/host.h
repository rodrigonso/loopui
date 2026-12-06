#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/ui/ui.h"

struct SArena;

namespace Host
{
    namespace FrameReason = UI::FrameReason;
    using Environment = UI::Environment;
    using WindowCommand = UI::WindowCommand;

    void RequestNextFrame(u32 reason);
    void RequestFrameAfter(u64 delayUs);

    u64 GetFrameTimeUs();
    f32 GetFrameDeltaMs();

    void RequestShutdown();

    const Environment& GetEnvironment();
    inline bool IsAutomated() { return GetEnvironment().Automated; }

    void RequestWindowCommand(WindowCommand command);

    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }
}
