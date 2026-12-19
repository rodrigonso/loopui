#pragma once
#include "loopui/platform/desktop/desktop_internal.h"
#include "loopui/platform/filesystem/filesystem_internal.h"
#include "loopui/platform/http/http.h"
#include "loopui/runtime/event_queue.h"

namespace Desktop::Internal
{
    struct Pending : Request
    {
        Callback CallbackFn = nullptr;
        Pending* Next = nullptr;
        Windowing::NativeWork ShowWork = {};
        Windowing::NativeWork CancelWork = {};
    };

    using Responder = void (*)(void* user, const Options& options, SArena* arena, Result* result);

    struct Context
    {
        bool (*Post)(Windowing::Handle, Windowing::NativeWork*) = Windowing::Post;
        Pending* First = nullptr;
        Pending* Last = nullptr;
        u32 Count = 0;
    };
}

namespace Http::Internal
{
    struct Transport
    {
        void* User = nullptr;
        bool (*Send)(void* user, RequestId id, const Request& request) = nullptr;
        void (*Completed)(void* user, const Response& response) = nullptr;
    };
}

namespace Runtime
{
    struct Services
    {
        Http::Internal::Transport Http = {};
        FileSystem::Internal::Hooks Files = {};
        Desktop::Internal::Responder Desktop = nullptr;
        void* DesktopUser = nullptr;
    };

    struct Context
    {
        EventQueue::Queue* Events = nullptr;
        Windowing::Handle Window = {};
        bool Headless = false;
        Services Hooks = {};
        Desktop::Internal::Context Desktop = {};
        struct
        {
            SArena* Storage = nullptr;
            SChar* Text = nullptr;
            u32 Length = 0;
        } Clipboard = {};
    };

    Context* Current();
    void Bind(Context* context);
    void SetServices(Context& context, const Services& hooks);

    struct ShutdownStatus
    {
        const char* Phase;
        u32 Id;
    };
    void NoteShutdown(const char* phase, u32 id = UINT32_MAX);
    ShutdownStatus ReadShutdownStatus();
}
