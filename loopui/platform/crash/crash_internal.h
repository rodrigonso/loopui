#pragma once
#include "loopui/core/crash_internal.h"
#include "loopui/core/types/basictypes.h"

namespace Crash
{
    void Install(const SChar* appName, const SChar* directory);

    void PrepareThread();
}

namespace Crash::Internal
{
    constexpr u32 MaxFrames = 64;

    struct Fault
    {
        const char* Kind = "fail";
        const SChar* Message = nullptr;
        const char* Text = nullptr;
        const char* Expression = nullptr;
        const char* File = nullptr;
        int Line = 0;
        bool HasCode = false;
        u64 Code = 0;
        bool HasAddress = false;
        u64 Address = 0;
        const char* Access = nullptr;
        u64 Frames[MaxFrames] = {};
        u32 FrameCount = 0;
    };

    bool Enter();
    void Report(const Fault& fault);
    [[noreturn]] void Die(Fault& fault);

    void InstallHandlers();
    u32 CaptureStack(u64* frames, u32 capacity);
    bool FindModule(u64 address, u64* base, char* path, u32 capacity);
    [[noreturn]] void Terminate();
}
