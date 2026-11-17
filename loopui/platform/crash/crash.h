#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

// How a LoopUI process dies, and what it leaves behind when it does.
//
// There is one way to fail on purpose: S_FAIL_IF and S_FAIL, below. A failed check, and a fault
// the process did not choose, such as a null dereference on any thread, both end in the same
// crash report: what went wrong, where the app was at the time, and the stack as raw addresses.
// The report is written without the heap, an arena or a lock, because the process that writes it
// is already broken, and it holds addresses rather than names for the same reason. The loopui
// CLI turns the addresses into functions and lines; see docs/harness.md.
//
// The report is <app>.crash.json next to the log, and its fields are those crash.cpp writes. A
// process with no directory to write to prints it to standard error instead.
namespace Crash
{
    // Catches the faults of every thread from here on, and names where the report goes. Null or
    // empty directory prints the report instead. Removes the report an earlier run left.
    // Runtime::InitializeProcess calls this before anything else; a check that fails earlier
    // still reports, to standard error.
    void Install(const SChar* appName, const SChar* directory);

    // Gives the calling thread what it needs to report a stack overflow of its own. Install does
    // this for its thread; each thread LoopUI starts calls it as it begins.
    void PrepareThread();

    // Reports and terminates. Use S_FAIL_IF and S_FAIL, which fill in the place.
    [[noreturn]] void Fail(const SChar* message, const char* expression, const char* file, int line);

    // Where the app is, kept current by the runtime so that a report can say. Each costs a store.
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
            // Interned by the UI and read only while Phase is Build, when both are live.
            const SChar* Element;
            const SChar* Parent;
            SChar Command[192];
        };
        extern Notes g_notes;

        constexpr const SChar* Message() { return nullptr; }
        constexpr const SChar* Message(const SChar* message) { return message; }
    }

    // The thread that drives the app's frames, and the frame it is on.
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
    // The element being built and its parent, by the ids the app gave them.
    inline void NoteElement(const SChar* id, const SChar* parent)
    {
        Internal::g_notes.Element = id;
        Internal::g_notes.Parent = parent;
    }
    // The automation command being run, as its words; null for none.
    void NoteCommand(const SChar* const* words, u32 count);

    // Address space in which a fault means one thing, which the report then says: what describes
    // the memory and the mistake, such as "frame memory, which lasts one frame". The text must
    // outlive the region. A few regions at a time; one too many is not noted.
    void NoteRegion(const void* base, u64 size, const char* what);
    void ForgetRegion(const void* base);
}

// Fails when the condition holds: S_FAIL_IF(index >= count), or with a reason,
// S_FAIL_IF(!arena, S("A context needs an arena")). The report carries the condition's text and
// the place either way, so a check with nothing more to say needs no message.
#define S_FAIL_IF(condition, ...)                                                                                                          \
    do                                                                                                                                     \
    {                                                                                                                                      \
        if (condition) [[unlikely]] ::Crash::Fail(::Crash::Internal::Message(__VA_ARGS__), #condition, __FILE_NAME__, __LINE__);           \
    } while (0)

// Fails: S_FAIL(S("Unknown event kind")), or S_FAIL() where the place says enough.
#define S_FAIL(...) ::Crash::Fail(::Crash::Internal::Message(__VA_ARGS__), nullptr, __FILE_NAME__, __LINE__)
