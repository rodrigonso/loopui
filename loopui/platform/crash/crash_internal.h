#pragma once
#include "loopui/core/crash.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Crash
{
    void Install(const SChar* appName, const SChar* directory);

    // Gives the calling thread what it needs to report a stack overflow of its own. Install does
    // this for its thread; each thread LoopUI starts calls it as it begins.
    void PrepareThread();
}

// The seam between the portable crash report (crash.cpp) and the backend that catches faults and
// reads stacks. Everything here runs in a process that is already broken: no heap, no arena, and
// no lock another thread may hold.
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
    [[noreturn]] void FailPlatform(const SChar* message, const char* expression, const char* file, int line);

    void InstallHandlers();
    u32 CaptureStack(u64* frames, u32 capacity);
    bool FindModule(u64 address, u64* base, char* path, u32 capacity);
    [[noreturn]] void Terminate();
}
