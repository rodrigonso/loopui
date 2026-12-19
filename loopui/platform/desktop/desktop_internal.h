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

    struct Request
    {
        SArena* Arena = nullptr;
        Options Input = {};
        Result Output = {};
        Windowing::Handle Owner = {};
        void* Dialog = nullptr; // Native thread only.
        u32 Cancelled = 0;
        SLock Lock = {};
        Dispatch::Target Events = {};
        u32 References = 1;
        u32 Done = 0;
    };

    constexpr u32 MaxPaths = 4096;
    SChar* AllocatePath(SArena* arena, size_t length);
    void Release(Request* request);

    // Native thread. Present must call Complete exactly once, including after cancellation.
    void Present(Request* request);
    void Dismiss(Request* request);
    void Complete(Request* request, Status status, u32 error = 0);
}
