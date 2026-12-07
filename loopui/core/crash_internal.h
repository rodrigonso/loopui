#pragma once
#include "loopui/core/crash.h"

namespace Crash
{
    enum class Phase : u32
    {
        None = 0,
        Initialize,
        Dispatch,
        Begin,
        Build,
        Layout,
        Render,
        End,
        Shutdown,
    };

    void NoteFrame(u64 thread, u32 frame);
    void NotePhase(Phase phase);
    void NoteElement(const SChar* id, const SChar* parent);
    void NoteCommand(const SChar* const* words, u32 count);

    // Address space in which a fault means one thing, which the report then says: what describes
    // the memory and the mistake, such as "frame memory, which lasts one frame". The text must
    // outlive the region. A few regions at a time; one too many is not noted.
    void NoteRegion(const void* base, u64 size, const char* what);
    void ForgetRegion(const void* base);
    void ForgetOverlappingRegions(const void* base, u64 size);

    namespace Internal
    {
        struct Notes
        {
            u64 UiThread;
            u32 Frame;
            Crash::Phase Phase;
            const SChar* Element;
            const SChar* Parent;
            SChar Command[192];
        };
        extern Notes g_notes;

        using FailHandlerFn = void (*)(const SChar* message, const char* expression, const char* file, int line);
        void SetFailHandler(FailHandlerFn handler);
        const char* FindRegion(u64 address);
    }
}
