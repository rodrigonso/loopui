#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

// The seam between the portable crash report (crash.cpp) and the backend that catches faults and
// reads stacks. Everything here runs in a process that is already broken: no heap, no arena, and
// no lock another thread may hold.
namespace Crash::Internal
{
    constexpr u32 MaxFrames = 64;

    struct Fault
    {
        // What happened, as the report's "kind": fail, access_violation, stack_overflow,
        // illegal_instruction, arithmetic, abort, trap or exception.
        const char* Kind = "fail";
        // Why, as UTF-16 or as UTF-8; either or neither.
        const SChar* Message = nullptr;
        const char* Text = nullptr;
        // A failed check: the condition's text and the place.
        const char* Expression = nullptr;
        const char* File = nullptr;
        int Line = 0;
        // The platform's code for a fault: an exception code or a signal number.
        bool HasCode = false;
        u64 Code = 0;
        // The address a fault touched, and how: read, write or execute; null when unknown.
        bool HasAddress = false;
        u64 Address = 0;
        const char* Access = nullptr;
        // The stack, innermost first, as addresses to look up: the address of the instruction
        // that faulted, and for each caller an address inside its call instruction.
        u64 Frames[MaxFrames] = {};
        u32 FrameCount = 0;
    };

    // ── crash.cpp ────────────────────────────────────────────────────────

    // Claims the process's one report. False when the calling thread already holds it, which
    // means reporting itself failed and the caller should terminate. A second thread never
    // returns: the first is about to end the process.
    bool Enter();
    // Writes the report. The caller has entered.
    void Report(const Fault& fault);
    // Enters, reads the calling thread's stack into fault, reports and terminates.
    [[noreturn]] void Die(Fault& fault);

    // ── The backend ──────────────────────────────────────────────────────

    // Routes the faults of every thread, and the C runtime's own ways of giving up, to Report.
    void InstallHandlers();
    // The calling thread's stack. Its innermost frames are the crash code's own.
    u32 CaptureStack(u64* frames, u32 capacity);
    // The module that holds an address: where it is loaded and its file's path, in UTF-8.
    bool FindModule(u64 address, u64* base, char* path, u32 capacity);
    // Ends the process as a crash, stopping first in a debugger that is attached.
    [[noreturn]] void Terminate();
}
