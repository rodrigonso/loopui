#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

struct SArena;

// Reads the report a crashed app leaves (loopui/platform/crash/crash.h) and names its stack. The
// app writes addresses, because a broken process should do as little as it can; the names come
// from the app's debugging information, read here, in a process that is whole.
namespace Harness
{
    // Where the crashed app's code came from, so that the report can point into it.
    struct CrashSources
    {
        // The app's source directory, which paths inside it are shown from; null when not known.
        const SChar* App = nullptr;
        // Directories of code that is not the app's own, though they may lie inside App: the
        // framework's.
        const SChar* const* Framework = nullptr;
        u32 FrameworkCount = 0;
        // The framework's checkout. Paths outside App are shown from here.
        const SChar* Root = nullptr;
    };

    // The report at path, as the loopui CLI shows it:
    //   { "kind": "access_violation", "detail": "write of 0x0", "at": "src/app.cpp:60",
    //     "thread": "ui", "frame": 6, "phase": "build", "element": "increment", "parent": "actions",
    //     "after": "click increment",
    //     "stack": [ "App::Build  src/app.cpp:60", "Runtime::Frame  loopui/runtime/context.cpp:310", "... 17 more" ],
    //     "reportPath": "..." }
    // A fault at an address the app marked (Crash::NoteRegion) has "memory", which says what the
    // address belongs to and so what the mistake was.
    // A failed check has "message" and "expression", either or both, and "check", the place of
    // the check itself. "at" is the innermost frame in the app's own code, which is where to
    // look first; it is absent when no frame is. The stack ends at the frame that runs the app's
    // callbacks, when it has one, and says how many frames lie below; the report file keeps them
    // all. A member is absent when the report does not say. False when there is no report to read.
    bool ReadCrash(SArena* arena, const SChar* path, const CrashSources& sources, Json::Value* crash);
}
