#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Crash
{
    void Install(const SChar* appName, const SChar* directory);

    // Gives the calling thread what it needs to report a stack overflow of its own. Install does
    // this for its thread; each thread LoopUI starts calls it as it begins.
    void PrepareThread();

    [[noreturn]] void Fail(const SChar* message, const char* expression, const char* file, int line);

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

        constexpr const SChar* Message() { return nullptr; }
        constexpr const SChar* Message(const SChar* message) { return message; }
    }

    inline void NoteFrame(u64 thread, u32 frame)
    {
        Internal::g_notes.UiThread = thread;
        Internal::g_notes.Frame = frame;
    }
    inline void NotePhase(Phase phase)
    {
        Internal::g_notes.Phase = phase;
        Internal::g_notes.Element = nullptr;
        Internal::g_notes.Parent = nullptr;
    }
    inline void NoteElement(const SChar* id, const SChar* parent)
    {
        Internal::g_notes.Element = id;
        Internal::g_notes.Parent = parent;
    }
    void NoteCommand(const SChar* const* words, u32 count);

    // Address space in which a fault means one thing, which the report then says: what describes
    // the memory and the mistake, such as "frame memory, which lasts one frame". The text must
    // outlive the region. A few regions at a time; one too many is not noted.
    void NoteRegion(const void* base, u64 size, const char* what);
    void ForgetRegion(const void* base);
}

#define S_FAIL_IF(condition, ...)                                                                                                          \
    do                                                                                                                                     \
    {                                                                                                                                      \
        if (condition) [[unlikely]] ::Crash::Fail(::Crash::Internal::Message(__VA_ARGS__), #condition, __FILE_NAME__, __LINE__);           \
    } while (0)

#define S_FAIL(...) ::Crash::Fail(::Crash::Internal::Message(__VA_ARGS__), nullptr, __FILE_NAME__, __LINE__)
