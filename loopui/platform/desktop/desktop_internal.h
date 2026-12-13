#pragma once
#include "loopui/platform/desktop/desktop.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/core/types/synchronization.h"

namespace Desktop::Internal
{
    enum class Operation : u8 { OpenFile, SaveFile, PickFolder, Message, OpenUrl, OpenPath, RevealPath };

    struct Options
    {
        Operation Op = {};
        const SChar* Target = nullptr;
        const SChar* Title = nullptr;
        const SChar* Directory = nullptr;
        const SChar* Name = nullptr;
        const SChar* Extension = nullptr;
        const FileFilter* Filters = nullptr;
        u32 FilterCount = 0;
        bool Multiple = false;
        bool AllowOtherTypes = false;
        MessageOptions Message = {};
    };

    using Responder = void (*)(void* user, const Options& options, SArena* arena, Result* result);

    struct Request
    {
        SArena* Arena = nullptr;
        Options Input = {};
        Result Output = {};
        Callback CallbackFn = nullptr;
        Request* Next = nullptr;
        Windowing::NativeWork ShowWork = {};
        Windowing::NativeWork CancelWork = {};
        Windowing::Handle Owner = {};
        void* Dialog = nullptr; // Native thread only.
        u32 Cancelled = 0;
        SLock Lock = {};
        EventQueue::Queue* Events = nullptr;
        u32 References = 1;
        u32 Done = 0;
    };

    struct Context
    {
        Windowing::Handle Window = {};
        EventQueue::Queue* Events = nullptr;
        bool (*Post)(Windowing::Handle, Windowing::NativeWork*) = Windowing::Post;
        Responder Respond = nullptr;
        void* User = nullptr;
        Request* First = nullptr;
        Request* Last = nullptr;
        u32 Count = 0;
    };

    constexpr u32 MaxInputBytes = 256 * 1024;
    constexpr u32 MaxPaths = 4096;
    constexpr u32 RequestReserve = 1 << 20;
    constexpr u32 MultipleReserve = 8 << 20;
    SChar* AllocatePath(SArena* arena, size_t length);

    void Bind(Context* context);
    void PresentNext();
    void Dispatch();
    void Shutdown();

    // Native thread. Present must call Complete exactly once, including after cancellation.
    void Present(Request* request);
    void Dismiss(Request* request);
    void Complete(Request* request, Status status, u32 error = 0);
}
